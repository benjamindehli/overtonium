# MTS-ESP client

`libMTSClient.h` and `libMTSClient.cpp` are ODDSound's MTS-ESP client, copied unchanged from the `Client` folder of https://github.com/ODDSound/MTS-ESP at commit f214739b8832e7f297cb9970d0c0efbf783f1462. `LICENSE` is that repository's licence, 0BSD.

They are compiled through `Source/MtsEspClient.cpp`, which turns off warnings for them alone, and used through `Source/MtsEsp.h`. To update them, copy the two files from a newer commit, change the commit above, and build.

The client holds the MTS-ESP library open from when the plugin loads until it unloads, in a static object of its own. The rest of Overtonium holds nothing in a static.
