HomemadeNX uLoader from f351494d72205c8bb30d4e5dc74c7af772c176c2.
https://github.com/Paradisz/HomemadeNX

The only DashX360 change is the uLoader log directory in
libs/uCommon/source/ul/ul_Result.cpp. Generated result definitions are included.

With devkitPro switch-dev active, in this directory run:
  make -C projects/uLoader UL_DEFS='-DUL_MAJOR=1 -DUL_MINOR=0 -DUL_MICRO=0 -DUL_VERSION=\"1.0.0\"'

In sd-root/switch/dashx360switch/loader/ install uLoader.nso as main,
uLoader_applet.npdm as applet.npdm, and uLoader_application.npdm
as application.npdm.
