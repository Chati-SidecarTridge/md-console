/**
 * File: download.c
 * Author: Diego Parrilla Santamaría
 * Date: February 2025, February 2026
 * Copyright: 2025-2026 - GOODDATA LABS
 * Description: Download files. Wrapper for HTTP and SD card.
 */

#include "download.h"

#include <strings.h>

#include "crc32.h"
#include "httphdr.h"
#include "urlparse.h"

// Download
static FIL file;
static download_status_t downloadStatus = DOWNLOAD_STATUS_IDLE;
static download_err_t downloadError = DOWNLOAD_OK;
static HTTPC_REQUEST_T request = {0};
static char filepath[DOWNLOAD_URL_SIZE] = {0};
static char destination[DOWNLOAD_BUFFLINE_SIZE] = {0};  // "": the URL's name
static bool filepathTooLong = false;
static download_url_components_t components;
static download_file_t fileUrl;
static int httpStatus = 0;

// A redirect or a retry is started from download_poll(), never from inside
// an lwIP callback, which would reenter the stack.
static bool redirectPending = false;
static bool retryPending = false;
static bool settling = false;
// The response arrived whole; download_poll() declares the download
// completed once the queued body is on the card, never before.
static bool transferDone = false;
static int redirectHops = 0;
static int hopRetries = 0;
static char nextUrl[DOWNLOAD_URL_SIZE] = {0};     // the redirect target
static char currentUrl[DOWNLOAD_URL_SIZE] = {0};  // the request in flight
static char location[DOWNLOAD_URL_SIZE] = {0};    // off the 4 KB stack
static absolute_time_t reissueAt;

// The body is queued by the receive callback and written by download_poll(),
// in pieces of two sectors, as many per call as fit in the caller's budget
// (download_setWriteBudget(); none when none fits), with the network polled between
// them. The data not yet written holds the TCP window shut, so the server
// sends no faster than the card takes it. Writing each packet from the
// callback as it arrived, several per pass, held the ST's 1 KB commands for
// 41 ms each during a download and failed 3 of 3,000 (md-microfirmware-
// template); a whole 4 KB chunk blocked about 16 ms, most of a frame. A piece
// shorter than DOWNLOAD_WRITE_PIECE is written only once the response is
// whole, so every write starts on a sector boundary and FatFs never reads a
// sector back to fill it.
#define DOWNLOAD_WRITE_PIECE 1024
static struct pbuf *pending = NULL;
static struct altcp_pcb *pendingConn = NULL;
static uint8_t *writeChunk = NULL;  // on the heap only while a download runs
// The time a download_poll() may spend writing pieces (download_setWriteBudget):
// a piece starts only if its expected cost (the recent pieces': rises at
// once, falls slowly) fits, and none at all when the budget is 0; but the
// body never waits longer than DOWNLOAD_WRITE_STARVE_US for a piece.
#define DOWNLOAD_WRITE_STARVE_US 100000u
// A budget this large always writes a piece, however long the recent ones
// took: the caller's fixed budget after a late frame.
#define DOWNLOAD_WRITE_ONE_US 5000u
static uint32_t writeBudgetUs = 5000;
static uint32_t pieceUs = 4000;
static uint32_t lastPieceAt;
// What the file must be, checked before it is renamed into place (size 0:
// not checked), and what this hop's file is so far: restarted with the file
// on a redirect or a retry.
static uint32_t expectSize = 0, expectCrc = 0;
static uint32_t fileBytes = 0, fileCrc = 0;
// download_cancel(): honoured by the callbacks, which abort the connection
// as lwIP expects (altcp_abort, then ERR_ABRT), and by download_poll(); a
// cancelled download is never retried or redirected.
static volatile bool cancelRequested = false;
static download_stats_t stats;

// The temporary file a download writes to: tmp.download and tmp1.download
// in turn, one download after the other, so a finished file can wait for its
// rename (download_getTmpPath()) while the next one already writes.
static int tmpSlot = 1;
static void getTmpFilenamePath(char filename[DOWNLOAD_BUFFLINE_SIZE]) {
  snprintf(
      filename, DOWNLOAD_BUFFLINE_SIZE, "%s/tmp%s.download",
      settings_find_entry(aconfig_getContext(), ACONFIG_PARAM_FOLDER)->value,
      tmpSlot ? "1" : "");
}

void download_getTmpPath(char out[DOWNLOAD_BUFFLINE_SIZE]) {
  getTmpFilenamePath(out);
}

// Close and delete the temporary file, so a failed or redirected transfer
// never leaves a partial body, an error page or a redirect page behind.
static void deleteTmpFile(void) {
  char filename[DOWNLOAD_BUFFLINE_SIZE] = {0};
  f_close(&file);
  getTmpFilenamePath(filename);
  f_unlink(filename);
}

static void dropPending(void) {
  if (pending != NULL) {
    pbuf_free(pending);
    pending = NULL;
  }
}

static void fail(download_err_t err) {
  downloadError = err;
  downloadStatus = DOWNLOAD_STATUS_FAILED;
  dropPending();
  deleteTmpFile();
}

// The result callback runs from lwIP's poll, which may run while the frame
// waits for the ST (fb_set_wait_hook): it leaves the card to download_poll().
static bool failPending = false;
static void failSoon(download_err_t err) {
  downloadError = err;
  failPending = true;
}

// Write one piece of the queued body, and open the TCP window by as much
// while the connection is still up (httpc frees it when the request ends).
// False when there is no whole piece to write yet, or the write failed.
static bool writePendingPiece(void) {
  u16_t len = (pending->tot_len < DOWNLOAD_WRITE_PIECE) ? pending->tot_len
                                                        : DOWNLOAD_WRITE_PIECE;
  if (len < DOWNLOAD_WRITE_PIECE && !request.complete) {
    return false;  // the rest of the piece is still on its way
  }
  pbuf_copy_partial(pending, writeChunk, len, 0);
  UINT written = 0;
  uint32_t t0 = time_us_32();
  FRESULT res = f_write(&file, writeChunk, len, &written);
  uint32_t took = time_us_32() - t0;
  pieceUs = took > pieceUs ? took : pieceUs - (pieceUs - took) / 8;
  lastPieceAt = t0 + took;
  stats.writeUs += took;
  if (took > stats.longestWriteUs) stats.longestWriteUs = took;
  stats.writes++;
  stats.bytes += written;
  fileBytes += written;
  fileCrc = crc32_update(fileCrc, writeChunk, written);
  pending = pbuf_free_header(pending, len);
  if (res != FR_OK || written != len) {
    DPRINTF("Error writing to file: %i\n", res);
    if (request.complete) {
      fail(DOWNLOAD_TRANSFER_ERROR);
    } else {
      // The result callback, called from the abort, fails the download.
      downloadError = DOWNLOAD_TRANSFER_ERROR;
      altcp_abort(pendingConn);
    }
    return false;
  }
  if (!request.complete) {
    altcp_recved(pendingConn, len);
  }
  return true;
}

// The queued body's pieces, within the budget, the network polled between
// them so more of the body keeps arriving.
static void writePending(void) {
  uint32_t t0 = time_us_32();
  int written = 0;
  while (pending != NULL) {
    uint32_t now = time_us_32();
    bool starved = now - lastPieceAt >= DOWNLOAD_WRITE_STARVE_US;
    bool one = written == 0 && writeBudgetUs >= DOWNLOAD_WRITE_ONE_US;
    if ((now - t0) + pieceUs > writeBudgetUs && !starved && !one) break;
    if (!writePendingPiece()) break;
    written++;
    if (!request.complete) {
      async_context_poll(cyw43_arch_async_context());
    }
  }
}

// Parses a URL into its components with Booster's urlparse. Returns
// DOWNLOAD_OK, or the reason it cannot be used: a URL or a part that does not
// fit is refused, never cut short.
static download_err_t parseUrl(const char *url,
                               download_url_components_t *components) {
  if (strlen(url) >= DOWNLOAD_URL_SIZE) {
    return DOWNLOAD_URLTOOLONG_ERROR;
  }
  if (urlparse_parse(url, components) != 0) {
    memset(components, 0, sizeof(*components));
    return DOWNLOAD_CANNOTPARSEURL_ERROR;
  }
  return DOWNLOAD_OK;
}

// The name the file is saved under: the last segment of the URL's path,
// without a query string or fragment ('?' is not a legal FAT character).
static void filenameFromUri(const char *uri, download_file_t *file) {
  memset(file, 0, sizeof(download_file_t));
  const char *lastSlash = strrchr(uri, '/');
  const char *filenameStart = lastSlash ? lastSlash + 1 : uri;
  size_t len = strcspn(filenameStart, "?#");
  if (len >= sizeof(file->filename)) {
    len = sizeof(file->filename) - 1;
  }
  memcpy(file->filename, filenameStart, len);
  if (file->filename[0] == '\0') {
    snprintf(file->filename, sizeof(file->filename), "default.bin");
  }
}

// Resolve a Location value against the request that produced it: an absolute
// URL passes through; a host-relative ("/path") or path-relative target is
// rebuilt from the current scheme, host, port and URI. False if the result
// does not fit.
static bool resolveRedirectUrl(const char *target, char *out, size_t outLen) {
  char hostPort[DOWNLOAD_HOSTNAME_SIZE + 8];
  if (components.port != 0) {
    snprintf(hostPort, sizeof(hostPort), "%s:%u", components.host,
             components.port);
  } else {
    snprintf(hostPort, sizeof(hostPort), "%s", components.host);
  }
  int len;
  if (strstr(target, "://") != NULL) {
    len = snprintf(out, outLen, "%s", target);
  } else if (target[0] == '/') {
    len = snprintf(out, outLen, "%s://%s%s", components.protocol, hostPort,
                   target);
  } else {
    const char *lastSlash = strrchr(components.uri, '/');
    int baseLen = lastSlash ? (int)(lastSlash - components.uri) + 1 : 0;
    len = snprintf(out, outLen, "%s://%s%.*s%s", components.protocol, hostPort,
                   baseLen, components.uri, target);
  }
  return len > 0 && (size_t)len < outLen;
}

// Queue the body for download_poll() to write. The body of a redirect is read
// and dropped.
static err_t httpClientReceiveFileFn(__unused void *arg, struct altcp_pcb *conn,
                                     struct pbuf *ptr, err_t err) {
  // Check for null input or errors
  if (ptr == NULL) {
    DPRINTF("End of data or connection closed by the server.\n");
    return ERR_OK;  // Signal the connection closure
  }

  if (err != ERR_OK) {
    DPRINTF("Error receiving file: %i\n", err);
    pbuf_free(ptr);
    return ERR_VAL;  // Invalid input or error occurred
  }

  if (cancelRequested) {
    pbuf_free(ptr);
    altcp_abort(conn);
    return ERR_ABRT;
  }

  if (redirectPending) {
    altcp_recved(conn, ptr->tot_len);
    pbuf_free(ptr);
    return ERR_OK;
  }

  if (pending == NULL) {
    pending = ptr;
  } else {
    pbuf_cat(pending, ptr);
  }
  pendingConn = conn;
  downloadStatus = DOWNLOAD_STATUS_IN_PROGRESS;
  return ERR_OK;
}

// The response's headers. Only a 2xx reaches the file. A redirect records its
// target and lets the response finish and close normally: aborting it left
// lwIP unable to open later connections, in Booster. Anything else is aborted
// before its body.
static err_t httpClientHeaderCheckSizeFn(__unused httpc_state_t *connection,
                                         __unused void *arg, struct pbuf *hdr,
                                         u16_t hdrLen,
                                         __unused u32_t contentLen) {
  if (cancelRequested) {
    return ERR_ABRT;  // httpc aborts the connection
  }
  char *headerData = malloc(hdrLen + 1);
  if (headerData == NULL) {
    downloadError = DOWNLOAD_TRANSFER_ERROR;
    return ERR_MEM;  // Memory allocation failed
  }
  pbuf_copy_partial(hdr, headerData, hdrLen, 0);
  headerData[hdrLen] = '\0';  // Null-terminate the string

  // The status line comes first: "HTTP/1.x NNN ...".
  httpStatus = 0;
  if (strncmp(headerData, "HTTP/", 5) == 0) {
    const char *statusStart = strchr(headerData, ' ');
    if (statusStart != NULL) {
      httpStatus = atoi(statusStart + 1);
    }
  }
  DPRINTF("HTTP status %d\n", httpStatus);

  if (httpStatus == 301 || httpStatus == 302 || httpStatus == 303 ||
      httpStatus == 307 || httpStatus == 308) {
    if (redirectHops >= DOWNLOAD_MAX_REDIRECTS) {
      DPRINTF("More than %d redirects\n", DOWNLOAD_MAX_REDIRECTS);
      downloadError = DOWNLOAD_TOOMANYREDIRECTS_ERROR;
    } else if (httphdr_find(headerData, "Location:", location,
                            sizeof(location)) &&
               resolveRedirectUrl(location, nextUrl, sizeof(nextUrl))) {
      DPRINTF("HTTP %d redirect to: %s\n", httpStatus, nextUrl);
      redirectPending = true;
      downloadStatus = DOWNLOAD_STATUS_IN_PROGRESS;
    } else {
      // Absent, empty, or longer than DOWNLOAD_URL_SIZE.
      DPRINTF("HTTP %d without a usable Location\n", httpStatus);
      downloadError = DOWNLOAD_HTTPSTATUS_ERROR;
    }
    free(headerData);
    return redirectPending ? ERR_OK : ERR_ABRT;
  }

  if (httpStatus < 200 || httpStatus >= 300) {
    free(headerData);
    DPRINTF("HTTP status %d: aborting before the body\n", httpStatus);
    downloadError = DOWNLOAD_HTTPSTATUS_ERROR;
    return ERR_ABRT;
  }
  // lwIP's client does not undo chunked framing, which would be written into
  // the file as if it were data. (Booster's fix.)
  bool chunked = httphdr_is_chunked(headerData);
  free(headerData);
  if (chunked) {
    DPRINTF("Chunked transfer refused\n");
    downloadError = DOWNLOAD_CHUNKED_ERROR;
    return ERR_ABRT;
  }
  downloadStatus = DOWNLOAD_STATUS_IN_PROGRESS;
  stats.headersAt = time_us_32();
  return ERR_OK;  // Header check passed
}

static void httpClientResultCompleteFn(void *arg, httpc_result_t httpcResult,
                                       u32_t rxContentLen, u32_t srvRes,
                                       err_t err) {
  HTTPC_REQUEST_T *req = (HTTPC_REQUEST_T *)arg;
  DPRINTF("Request complete: result %d len %u server_response %u err %d\n",
          httpcResult, rxContentLen, srvRes, err);
  req->complete = true;

  // Followed by download_poll(), with the status held at in progress.
  if (redirectPending) {
    return;
  }
  // A failure the callbacks already named: a status, a write, the redirects.
  if (downloadError != DOWNLOAD_OK) {
    failSoon(downloadError);
    return;
  }
  // httpcResult first: a timeout arrives with err == ERR_OK and srvRes == 0.
  if (httpcResult != HTTPC_RESULT_OK) {
    if (hopRetries < DOWNLOAD_MAX_HOP_RETRIES) {
      dropPending();  // the retry starts the file again
      retryPending = true;
      downloadStatus = DOWNLOAD_STATUS_IN_PROGRESS;
      return;
    }
    failSoon(httpcResult == HTTPC_RESULT_ERR_TIMEOUT ? DOWNLOAD_TIMEOUT_ERROR
                                                     : DOWNLOAD_TRANSFER_ERROR);
    return;
  }
  if (srvRes < 200 || srvRes >= 300) {
    httpStatus = (int)srvRes;
    failSoon(DOWNLOAD_HTTPSTATUS_ERROR);
    return;
  }
  transferDone = true;
  stats.doneAt = time_us_32();
  downloadStatus = DOWNLOAD_STATUS_IN_PROGRESS;
}

// Start one request: the first, a redirect's target or a retry. The file is
// opened afresh each time, so it only ever holds the final response.
static download_err_t issue(const char *url) {
  fileBytes = 0;  // the file starts again with this request
  fileCrc = 0;
  download_err_t err = parseUrl(url, &components);
  if (err != DOWNLOAD_OK) {
    DPRINTF("Cannot use the URL: %i\n", err);
    return err;
  }

  // The scheme picks the transport, per URL. A build without HTTPS refuses
  // https:// instead of fetching the same path over plain HTTP.
  int https = httpc_scheme_is_https(components.protocol);
  if (https < 0) {
    DPRINTF("Unsupported scheme: %s\n", components.protocol);
    return DOWNLOAD_UNSUPPORTEDSCHEME_ERROR;
  }
#if APP_DOWNLOAD_HTTPS == 1
  struct altcp_tls_config *tlsConfig = NULL;
  if (https) {
    tlsConfig = httpc_shared_tls_config();
    if (tlsConfig == NULL) {
      return DOWNLOAD_CANNOTSTARTDOWNLOAD_ERROR;
    }
  }
#else
  if (https) {
    DPRINTF("HTTPS is not built in (APP_DOWNLOAD_HTTPS=0)\n");
    return DOWNLOAD_HTTPSNOTBUILT_ERROR;
  }
#endif

  // Open the file for writing to the folder of the apps to the tmp.download
  // file
  char filename[DOWNLOAD_BUFFLINE_SIZE] = {0};
  getTmpFilenamePath(filename);
  DPRINTF("Downloading to file: %s\n", filename);
  FRESULT res;

  // Close any previously open handle
  DPRINTF("Closing any previously open file\n");
  f_close(&file);

  // Open file for writing or create if it doesn't exist; a read-only one
  // left behind is made writable first (a lookup on the card, so only then).
  res = f_open(&file, filename, FA_WRITE | FA_CREATE_ALWAYS);
  if (res == FR_DENIED) {
    DPRINTF("Clearing the read-only attribute\n");
    f_chmod(filename, 0, AM_RDO);
    res = f_open(&file, filename, FA_WRITE | FA_CREATE_ALWAYS);
  }
  if (res == FR_LOCKED) {
    DPRINTF("File is locked. Attempting to resolve...\n");

    // Try to remove the file and create it again
    DPRINTF("Removing file and creating again\n");
    res = f_unlink(filename);
    if (res == FR_OK || res == FR_NO_FILE) {
      DPRINTF("File removed. Creating again\n");
      res = f_open(&file, filename, FA_WRITE | FA_CREATE_ALWAYS);
    }
  }

  if (res != FR_OK) {
    DPRINTF("Error opening file %s: %i\n", filename, res);
    return DOWNLOAD_CANNOTOPENFILE_ERROR;
  }

  if (url != currentUrl) {
    snprintf(currentUrl, sizeof(currentUrl), "%s", url);
  }
  httpStatus = 0;
  transferDone = false;
  if (downloadStatus != DOWNLOAD_STATUS_IN_PROGRESS) {
    downloadStatus = DOWNLOAD_STATUS_STARTED;
  }

  request.url = components.uri;
  request.hostname = components.host;
  request.port = components.port;  // 0 lets httpc pick the scheme's default
  DPRINTF("HOST: %s. PORT: %u. URI: %s\n", components.host, components.port,
          components.uri);
  request.headers_fn = httpClientHeaderCheckSizeFn;
  request.recv_fn = httpClientReceiveFileFn;
  request.result_fn = httpClientResultCompleteFn;
  request.callback_arg = &request;
#if APP_DOWNLOAD_HTTPS == 1
  request.tls_config = tlsConfig;
#endif
  DPRINTF("Download with %s\n", https ? "HTTPS" : "HTTP");
  int result = http_client_request_async(cyw43_arch_async_context(), &request);
  if (result != 0) {
    DPRINTF("Error initializing the download: %i\n", result);
    res = f_close(&file);
    if (res != FR_OK) {
      DPRINTF("Error closing file %s: %i\n", filename, res);
    }
    return DOWNLOAD_CANNOTSTARTDOWNLOAD_ERROR;
  }
  return DOWNLOAD_OK;
}

download_err_t download_start() {
  tmpSlot ^= 1;  // the other name: the last file may still wait for its rename
  cancelRequested = false;
  failPending = false;
  // Download the file at the URL set with download_setFilepath() to the app
  // folder, through tmp.download. It is saved under the name at the end of
  // that URL, whatever redirects it goes through.
  redirectPending = false;
  retryPending = false;
  settling = false;
  transferDone = false;
  downloadStatus = DOWNLOAD_STATUS_STARTED;
  redirectHops = 0;
  hopRetries = 0;
  httpStatus = 0;
  memset(&fileUrl, 0, sizeof(fileUrl));
  dropPending();
  download_err_t err = filepathTooLong ? DOWNLOAD_URLTOOLONG_ERROR
                                       : parseUrl(filepath, &components);
  memset(&stats, 0, sizeof(stats));
  stats.startUs = time_us_32();
  if (err == DOWNLOAD_OK && writeChunk == NULL) {
    writeChunk = malloc(DOWNLOAD_WRITE_PIECE);
    if (writeChunk == NULL) {
      err = DOWNLOAD_TRANSFER_ERROR;
    }
  }
  if (err == DOWNLOAD_OK) {
    filenameFromUri(components.uri, &fileUrl);
    err = issue(filepath);
  }
  downloadError = err;
  if (err != DOWNLOAD_OK) {
    downloadStatus = DOWNLOAD_STATUS_FAILED;
  }
  return err;
}

download_poll_t download_poll() {
  if (pending != NULL && !cancelRequested && !failPending) {
    writePending();
  }
  if (!request.complete) {
    // Never wait here: the caller's loop also answers the ST. Waiting up to
    // 100 ms per call for network work made the ST's commands wait as long
    // (measured on an ST: 153 ms per small command and 2 of 100 given up
    // during a download, against 2.1 ms without one).
    async_context_poll(cyw43_arch_async_context());
    if (!request.complete) {
      return DOWNLOAD_POLL_CONTINUE;
    }
    // The request ended in that poll: its last piece goes now, not a pass
    // later (a frame, for a file that fits one piece).
    if (pending != NULL && !cancelRequested && !failPending) {
      writePending();
    }
  }
  if (failPending) {
    failPending = false;
    fail(downloadError);
    return DOWNLOAD_POLL_ERROR;
  }
  if (cancelRequested && downloadStatus != DOWNLOAD_STATUS_FAILED) {
    fail(DOWNLOAD_FORCEDABORT_ERROR);  // whatever arrived goes with the file
    return DOWNLOAD_POLL_ERROR;
  }
  if (pending != NULL) {
    return DOWNLOAD_POLL_CONTINUE;  // what arrived before the close
  }
  if ((redirectPending || retryPending) && cancelRequested) {
    redirectPending = retryPending = false;
    fail(DOWNLOAD_FORCEDABORT_ERROR);
    return DOWNLOAD_POLL_ERROR;
  }
  if (redirectPending || retryPending) {
    if (!settling) {
      // The request just closed: wait before opening the next connection.
      settling = true;
      downloadStatus = DOWNLOAD_STATUS_IN_PROGRESS;
      reissueAt = make_timeout_time_ms(DOWNLOAD_SETTLE_MS);
    }
    if (absolute_time_diff_us(get_absolute_time(), reissueAt) > 0) {
      async_context_poll(cyw43_arch_async_context());
      return DOWNLOAD_POLL_CONTINUE;
    }
    const char *url = currentUrl;
    if (redirectPending) {
      redirectHops++;
      hopRetries = 0;
      url = nextUrl;
      DPRINTF("Following redirect %d/%d\n", redirectHops,
              DOWNLOAD_MAX_REDIRECTS);
    } else {
      hopRetries++;
      DPRINTF("Retrying, attempt %d/%d\n", hopRetries,
              DOWNLOAD_MAX_HOP_RETRIES);
    }
    redirectPending = false;
    retryPending = false;
    settling = false;
    download_err_t err = issue(url);
    if (err != DOWNLOAD_OK) {
      fail(err);
      return DOWNLOAD_POLL_ERROR;
    }
    return DOWNLOAD_POLL_CONTINUE;
  }
  if (downloadStatus == DOWNLOAD_STATUS_FAILED || !transferDone) {
    return DOWNLOAD_POLL_ERROR;
  }
  downloadStatus = DOWNLOAD_STATUS_COMPLETED;
  return DOWNLOAD_POLL_COMPLETED;
}

download_err_t download_finish() {
  free(writeChunk);
  writeChunk = NULL;
  dropPending();
  if (downloadStatus != DOWNLOAD_STATUS_COMPLETED) {
    // The failure already closed and deleted the temporary file.
    f_close(&file);
    DPRINTF("Error downloading: %i\n", downloadError);
    return (downloadError != DOWNLOAD_OK) ? downloadError
                                          : DOWNLOAD_FORCEDABORT_ERROR;
  }

  // Close the file
  int res = f_close(&file);
  if (res != FR_OK) {
    DPRINTF("Error closing tmp file: %i\n", res);
    return DOWNLOAD_CANNOTCLOSEFILE_ERROR;
  }
  if (expectSize != 0 && (fileBytes != expectSize || fileCrc != expectCrc)) {
    DPRINTF("Download is %lu bytes, CRC-32 %08lX: expected %lu, %08lX\n",
            (unsigned long)fileBytes, (unsigned long)fileCrc,
            (unsigned long)expectSize, (unsigned long)expectCrc);
    deleteTmpFile();
    downloadError = DOWNLOAD_CHECK_ERROR;
    return DOWNLOAD_CHECK_ERROR;
  }
  DPRINTF("File downloaded\n");

  return DOWNLOAD_OK;
}

void download_cancel(void) {
  if (downloadStatus == DOWNLOAD_STATUS_STARTED ||
      downloadStatus == DOWNLOAD_STATUS_IN_PROGRESS) {
    cancelRequested = true;
    downloadError = DOWNLOAD_FORCEDABORT_ERROR;
  }
}

void download_setExpected(uint32_t size, uint32_t crc) {
  expectSize = size;
  expectCrc = crc;
}

download_err_t download_confirm() {
  // The caller's destination, or the URL's name in the app folder.
  char fname[DOWNLOAD_BUFFLINE_SIZE] = {0};
  if (destination[0] != '\0') {
    snprintf(fname, sizeof(fname), "%s", destination);
  } else {
    snprintf(
        fname, sizeof(fname), "%s/%s",
        settings_find_entry(aconfig_getContext(), ACONFIG_PARAM_FOLDER)->value,
        fileUrl.filename);
  }

  DPRINTF("Writing file %s\n", fname);

  char tmpFname[DOWNLOAD_BUFFLINE_SIZE] = {0};
  getTmpFilenamePath(tmpFname);

  // Rename the tmp file to the final filename; an older file there goes
  // first, only when there is one (most downloads are new files).
  FRESULT res = f_rename(tmpFname, fname);
  if (res == FR_EXIST) {
    f_unlink(fname);
    res = f_rename(tmpFname, fname);
  }
  if (res != FR_OK) {
    DPRINTF("Error renaming file: %i\n", res);
    return DOWNLOAD_CANNOTRENAMEFILE_ERROR;
  }
  DPRINTF("Written file %s\n", fname);
  return DOWNLOAD_OK;
}

download_status_t download_getStatus() { return downloadStatus; }

void download_setStatus(download_status_t status) { downloadStatus = status; }

const char *download_getFilepath() { return filepath; }

void download_setFilepath(const char *path) {
  // A URL that does not fit is refused by download_start(), never cut short.
  filepathTooLong = strlen(path) >= sizeof(filepath);
  strncpy(filepath, path, sizeof(filepath) - 1);
  filepath[sizeof(filepath) - 1] = '\0';
}

void download_setWriteBudget(uint32_t us) { writeBudgetUs = us; }

void download_getStats(download_stats_t *out) {
  *out = stats;
  out->elapsedUs = time_us_32() - stats.startUs;
}

void download_setDestination(const char *path) {
  snprintf(destination, sizeof(destination), "%s", path ? path : "");
}

const download_url_components_t *download_getUrlComponents() {
  return &components;
}

const char *download_getFilename() { return fileUrl.filename; }

download_err_t download_getError() { return downloadError; }

int download_getHttpStatus() { return httpStatus; }
