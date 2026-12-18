# md-console's own GDB commands, loaded by `tools/dev/swd.py gdb`.
# Plain GDB command language: the arm-none-eabi-gdb in use may have no Python.

# console-frames: the framebuffer's handshake with the ST.
define console-frames
  printf "  frames published       %u\n", fb_frame_tick
  printf "  blits acknowledged     %u\n", s_vbl_seen
  printf "  publishes timed out    %u\n", fbAckTimeouts
end
document console-frames
Frames the RP published, blits the ST acknowledged, publishes that timed out.
end

# console-input: the IKBD decoder's counts.
define console-input
  printf "  IKBD bytes             %u\n", ikbdBytes
  printf "  ACIA overruns          %u\n", ikbdOverruns
  printf "  resyncs                %u\n", ikbdResyncs
  printf "  count mismatches       %u\n", ikbdCountMismatches
  printf "  ROM3 ring overruns     %u\n", commOverruns
end
document console-input
The IKBD decoder's counts and the ROM3 ring's overruns.
end

# console-audio: the audio writer.
define console-audio
  printf "  output (1 YM, 2 DMA)   %u\n", audioOutput
  printf "  slices written         %u\n", audioSlicesWritten
  printf "  slices late            %u\n", audioLateSlices
  printf "  underruns              %u\n", audioUnderruns
end
document console-audio
The audio writer's output and counts.
end

# console-session: what the ST reported at its last boot.
define console-session
  printf "  ST hellos              %u\n", stSessionHellos
  printf "  ST features (1 blitter) %u\n", stSessionFeatures
end
document console-session
The ST's hellos and features.
end
