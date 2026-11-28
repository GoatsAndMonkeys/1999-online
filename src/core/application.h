// application.h — MonsterMesh app entry: display bring-up, input, main loop.
#pragma once

namespace mm {

class Application {
public:
    // Flags:
    //   --shots <dir>   headless: render every screen x demo state to PNGs, exit
    //   --screen <slug> start on a screen (menu party daycare breeding gyms battle wifi)
    //   --demo          force demo data (no daemon IPC)
    //   --exit-on-back  with --screen: backing out of that screen quits (a
    //                   launcher such as Ground0 opened it directly)
    //   --window        desktop build: just the screen, in a plain resizable
    //                   window (no simulator shell or on-screen keys)
    //   --scale N       with --window: start at N x 320x170 (default 3, 1-8)
    int run(int argc, char** argv);
};

} // namespace mm
