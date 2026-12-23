ExtraPorts view port verification
=================================

Scripts
-------
  verify.py      end-to-end check of the ExtraPorts geometry and of the
                 interaction with the "share display" selection
  mouse_probe.py checks that a pointer event received on an extra port moves
                 the system cursor to the expected screen position
  content_probe.py compares the pixels an extra port delivers with a screen
                 capture of the same monitor (a notepad window is used as a
                 known probe area)
  rfb_probe.py   minimal RFB client (Raw encoding only) used by both
  monitors.py    live monitor layout (per monitor DPI aware view = the
                 coordinate space of the server frame buffer, plus the
                 non DPI aware view for diagnostics)

Requirements: Python 3, pycryptodome (VNC authentication), a built
tvnserver.exe.

Usage
-----
  python _test/verify.py
  python _test/mouse_probe.py
  python _test/content_probe.py

Both scripts rewrite a few TightVNC registry values (HKCU\\Software\\TightVNC
\\Server) for the duration of the run and restore them afterwards.  They use
the ports 5991..5998 only.

Running next to an already running TightVNC server
--------------------------------------------------
tvnserver.exe refuses to start twice (single instance mutex
"tvnserverApplication" and the control pipe), so while another instance is
running the test needs a build with renamed instance names.  Temporarily
replace, in tvnserver-app/NamingDefs.cpp,

  "tvnserverApplication"              -> "tvnserverApplication_TESTBUILD"
  "tvnserverServiceControlSlave"      -> "tvnserverServiceControlSlave_TESTBUILD"
  "TightVNC_Application_Control"      -> "TightVNC_Application_Control_TESTBUILD"

rebuild, then point the test at that binary:

  set TVNSERVER_EXE=D:\\path\\to\\tvnserver.exe
  python _test/verify.py

Do not commit that rename: it only exists so that the test can run next to
the user's own server.
