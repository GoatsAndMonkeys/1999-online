// audio_player_test.cpp — shared-mpv plumbing: IPC reply parsing, mapping
// mpv's current path back to a list and index, and the runtime directory.
//
// Build (from the project root):
//   c++ -std=c++17 -Wall -Wextra -I src/backend tests/backend/audio_player_test.cpp \
//     src/backend/audio_player.cpp src/backend/mm_json.cpp -o <out>/audio_player_test
//
// Usage:
//   audio_player_test
// Starts no player and opens no socket.
#include "audio_player.h"
#include "mm_json.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include <vector>

using namespace mm;
using Kind = AudioPlayer::Kind;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        if (cond) ++g_pass;                                                    \
        else { ++g_fail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

int main() {
    // ── IPC replies ─────────────────────────────────────────────────────────
    JsonValue d;
    std::string err;
    CHECK(AudioPlayer::parse_ipc_reply(R"({"data":"/m/a.mp3","request_id":7,"error":"success"})", 7, d, err));
    CHECK(err == "success" && d.is_string() && d.str() == "/m/a.mp3");

    CHECK(AudioPlayer::parse_ipc_reply(R"({"data":12.75,"request_id":3,"error":"success"})", 3, d, err));
    CHECK(d.is_number() && static_cast<int>(d.as_double()) == 12);

    CHECK(AudioPlayer::parse_ipc_reply(R"({"data":true,"error":"success","request_id":4})", 4, d, err));
    CHECK(d.as_bool(false));

    // An error reply is still the reply to that request.
    CHECK(AudioPlayer::parse_ipc_reply(R"({"request_id":5,"error":"property unavailable"})", 5, d, err));
    CHECK(err == "property unavailable" && d.is_null());

    // Someone else's reply, an event, junk: not ours.
    CHECK(!AudioPlayer::parse_ipc_reply(R"({"data":1,"request_id":6,"error":"success"})", 7, d, err));
    CHECK(!AudioPlayer::parse_ipc_reply(R"({"event":"end-file","reason":"eof"})", 7, d, err));
    CHECK(!AudioPlayer::parse_ipc_reply(R"({"event":"x","request_id":7})", 7, d, err));
    CHECK(!AudioPlayer::parse_ipc_reply("not json", 7, d, err));
    CHECK(!AudioPlayer::parse_ipc_reply("[1,2]", 7, d, err));
    CHECK(!AudioPlayer::parse_ipc_reply("", 7, d, err));

    // A playlist reply: the filenames come back in order.
    CHECK(AudioPlayer::parse_ipc_reply(
        R"({"data":[{"filename":"/m/a.mp3","current":true,"playing":true,"id":1},{"filename":"/m/b \"x\".ogg","id":2}],"request_id":9,"error":"success"})",
        9, d, err));
    CHECK(d.is_array() && d.size() == 2);
    CHECK(d[0].get_string("filename") == "/m/a.mp3" && d[1].get_string("filename") == "/m/b \"x\".ogg");

    // ── Path → list and index ───────────────────────────────────────────────
    std::vector<AudioPlayer::Track> files = {{"/m/a.mp3", "a", "mp3"}, {"/m/b.ogg", "b", "ogg"},
                                             {"/m/a.mp3", "a again", "mp3"}};
    std::vector<AudioPlayer::Station> stations(2), retro(1);
    stations[0].url = "https://stream.example/1";
    stations[1].url = "https://stream.example/2";
    retro[0].url = "http://retro.example/fm";

    Kind k = Kind::None;
    int i = -1;
    CHECK(AudioPlayer::locate("/m/b.ogg", -1, files, stations, retro, k, i) && k == Kind::File && i == 1);
    CHECK(AudioPlayer::locate("/m/a.mp3", -1, files, stations, retro, k, i) && k == Kind::File && i == 0);
    // mpv's playlist-pos settles a path that is in the list twice.
    CHECK(AudioPlayer::locate("/m/a.mp3", 2, files, stations, retro, k, i) && k == Kind::File && i == 2);
    // A hint that points at something else is ignored.
    CHECK(AudioPlayer::locate("/m/b.ogg", 0, files, stations, retro, k, i) && k == Kind::File && i == 1);
    CHECK(AudioPlayer::locate("/m/b.ogg", 99, files, stations, retro, k, i) && i == 1);
    CHECK(AudioPlayer::locate("https://stream.example/2", 1, files, stations, retro, k, i) &&
          k == Kind::Station && i == 1);
    CHECK(AudioPlayer::locate("http://retro.example/fm", 4, files, stations, retro, k, i) &&
          k == Kind::Retro && i == 0);
    k = Kind::Station;
    i = 5;
    CHECK(!AudioPlayer::locate("/elsewhere/c.flac", 0, files, stations, retro, k, i));
    CHECK(k == Kind::Station && i == 5);                 // untouched on a miss
    CHECK(!AudioPlayer::locate("", 0, files, stations, retro, k, i));
    CHECK(!AudioPlayer::locate("/m/a.mp3", 0, {}, {}, {}, k, i));

    // ── Runtime directory ───────────────────────────────────────────────────
    setenv("XDG_RUNTIME_DIR", "/run/user/1000", 1);
    CHECK(AudioPlayer::runtime_dir() == "/run/user/1000/1999online");
    CHECK(AudioPlayer::socket_path() == "/run/user/1000/1999online/amp.sock");
    CHECK(AudioPlayer::now_playing_path() == "/run/user/1000/1999online/now-playing.json");
    unsetenv("XDG_RUNTIME_DIR");
    CHECK(AudioPlayer::runtime_dir() == "/tmp/1999online-" + std::to_string(getuid()));
    setenv("XDG_RUNTIME_DIR", "", 1);
    CHECK(AudioPlayer::runtime_dir() == "/tmp/1999online-" + std::to_string(getuid()));

    std::printf("audio_player_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
