// audio_player.h — MeshAmp's playback backend.
//
// Plays local music files and NTS Radio streams with an external player:
// no shell, no audio library.
//
// mpv (preferred) is shared: it runs detached in its own session, owns the
// whole current list as its playlist (so it moves on to the next track by
// itself) and is driven over its JSON IPC socket,
//   $XDG_RUNTIME_DIR/1999online/amp.sock   (else /tmp/1999online-<uid>/)
// Quitting 1999 Online leaves the music playing; the next start, palmtop
// screen or HDMI desktop window alike, attaches to the same player and maps
// what it is playing back to files() / stations() / retro() and index().
// Next to the socket, now-playing.json says what is on for anyone else.
//
// ffplay is the fallback: a child of the app, one process at a time, stopped
// with SIGTERM and reaped; tick() moves on to the next local file.
//
// Threading: every method is for the UI thread. refresh_stations() does its
// network work on a background thread and hands the result back through a
// mutex-guarded mailbox that tick() drains, so the lists never change under
// the caller between two tick()s.
#pragma once

#include <sys/types.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "mm_json.h"

namespace mm {

class AudioPlayer {
public:
    enum class State : uint8_t { Stopped, Playing };
    enum class Kind : uint8_t { None, File, Station, Retro };

    struct Station {
        std::string name;        // "NTS 1", "Poolside"
        std::string short_name;  // big readout: "NTS 1", "MIX"
        std::string url;
        bool live = false;       // true: live channel; false: infinite mixtape
        std::string now;         // live channels: current show title ("" if unknown)
        std::string country;     // retro stations: ISO country code ("" if unknown)
    };
    struct Track {
        std::string path;
        std::string title;       // file name without directory and extension
        std::string ext;         // lower-case, no dot: "mp3"
    };

    AudioPlayer();
    ~AudioPlayer();              // stops an ffplay child; a shared mpv plays on
    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    // ── Library ─────────────────────────────────────────────────────────────
    const std::vector<Station>& stations() const { return stations_; }   // NTS Radio
    // 90s / 2000s internet radio from around the world: a built-in list picked
    // from the Radio Browser directory (radio-browser.info), each stream tested.
    const std::vector<Station>& retro() const { return retro_; }
    const std::vector<Track>& files();            // scans on first use
    void rescan_files();                          // re-read the music directory
    const std::string& music_dir() const { return music_dir_; }
    std::string music_dir_label() const;          // "~/Music"
    // Fetch the NTS mixtape list and the live "now playing" titles (curl, on a
    // background thread). Silent on failure; at most one request per minute.
    void refresh_stations();

    // ── Playback ────────────────────────────────────────────────────────────
    bool play_station(int index);                 // false: bad index / no player / spawn failed
    bool play_file(int index);
    bool play_retro(int index);
    void stop();                                  // mpv: quits it
    // Files on mpv: hold the place; play_file() of the same index resumes.
    // Streams and ffplay have nothing to hold, so this stops them.
    void pause();
    bool paused() const { return paused_; }
    bool next();                                  // within the current (or last) list, wraps
    bool prev();
    // mpv: follows the shared player (its track, place, pause; another 1999
    // Online may have changed it) and re-attaches when it comes back.
    // ffplay: reaps a finished child (auto-advances to the next local file).
    // Both: applies finished station refreshes. Call a few times per second.
    void tick();

    State state() const { return state_; }
    bool playing() const { return state_ == State::Playing; }
    Kind kind() const { return kind_; }           // what is (or was last) playing
    int index() const { return index_; }          // into files() / stations() / retro(); -1 if none
    std::string title() const;                    // track title, or show / station name
    int elapsed_seconds() const;                  // place in the current item; 0 if stopped

    // "mpv", "ffplay" or "none". Looked up on PATH (again on each play while "none").
    const char* backend_name();
    bool has_backend() { return backend_name()[0] != 'n'; }
    // True while attached to a shared mpv over its socket.
    bool shared() const { return ipc_fd_ >= 0; }

    // The folder holding amp.sock and now-playing.json:
    // $XDG_RUNTIME_DIR/1999online, else /tmp/1999online-<uid>. Not created.
    static std::string runtime_dir();
    static std::string socket_path() { return runtime_dir() + "/amp.sock"; }
    static std::string now_playing_path() { return runtime_dir() + "/now-playing.json"; }

    int volume() const { return volume_; }        // 0..100
    // With PipeWire's wpctl on PATH (the device), this is the system output
    // volume and applies at once, to a running player too; the player itself
    // is spawned at full volume. Otherwise it is stored and passed to the
    // player when it is next spawned.
    void set_volume(int v);
    bool system_volume() const { return sysvol_; }
    void toggle_mute();                           // system volume only
    bool muted() const { return muted_; }

    // ── PCM tap (for the visualizer) ────────────────────────────────────────
    // While on, a second process (ffmpeg) decodes what is playing to mono
    // 16-bit PCM at kTapRate and read_pcm() hands out whatever has arrived.
    // It is a separate decode of the same source: in step for files, a few
    // seconds off for radio streams. Without ffmpeg, has_tap() stays false.
    static constexpr int kTapRate = 11025;
    void set_tap(bool on);
    bool has_tap() const { return tap_fd_ >= 0; }
    size_t read_pcm(int16_t* out, size_t max_samples);   // never blocks

    // Bumped whenever anything a screen shows may have changed.
    uint32_t revision() const { return revision_; }

    // Parsers for the NTS public feed (exposed for tests). Return false and
    // leave `out` alone if the document is not what we expect.
    static bool parse_mixtapes(const std::string& json, std::vector<Station>& out);
    static bool parse_live(const std::string& json, std::string& now1, std::string& now2);
    // One line from mpv's IPC socket. True if it is the reply to `request_id`
    // (whatever its outcome); `error` is then mpv's "error" ("success" when it
    // worked) and `data` its "data". Events and other replies give false.
    static bool parse_ipc_reply(const std::string& line, int request_id, JsonValue& data,
                                std::string& error);
    // Find what mpv reports as playing (its "path": a file path or stream URL)
    // in the lists. `hint` (mpv's playlist-pos) settles an item listed twice.
    static bool locate(const std::string& path, int hint, const std::vector<Track>& files,
                       const std::vector<Station>& stations, const std::vector<Station>& retro,
                       Kind& kind, int& index);

private:
    enum class Backend : uint8_t { Unknown, None, Mpv, Ffplay };
    struct Mailbox;

    void find_backend();
    bool play_item(Kind kind, int index);
    bool spawn(const std::string& target);        // ffplay child
    void kill_child();
    // ── shared mpv ──
    std::vector<std::string> targets(Kind kind) const;
    bool spawn_mpv(Kind kind, int index);
    bool ipc_connect();
    void ipc_close();
    bool ipc_command(const std::string& args_json, JsonValue* data = nullptr, int timeout_ms = 400);
    void quit_mpv();
    void sync_mpv(bool full);
    void write_now_playing();
    void start_tap();
    void stop_tap();
    std::string current_target() const;
    void apply_mailbox();

    std::vector<Station> stations_;
    std::vector<Station> retro_;
    std::vector<Track> files_;
    bool scanned_ = false;
    std::string music_dir_;

    Backend backend_ = Backend::Unknown;
    std::string backend_path_;

    pid_t pid_ = -1;             // ffplay child
    int ipc_fd_ = -1;            // shared mpv socket
    int ipc_next_id_ = 1;
    std::string ipc_buf_;
    pid_t mpv_pid_ = -1;
    Kind playlist_kind_ = Kind::None;           // the list mpv holds as its playlist
    std::vector<std::string> playlist_;
    int playlist_count_ = -1;
    int elapsed_ = 0;                            // mpv time-pos
    bool paused_ = false;
    std::string other_title_;                    // mpv plays something not in our lists
    std::chrono::steady_clock::time_point last_connect_try_{};
    uint32_t written_rev_ = 0;
    bool tap_on_ = false;
    pid_t tap_pid_ = -1;
    int tap_fd_ = -1;
    State state_ = State::Stopped;
    Kind kind_ = Kind::None;
    int index_ = -1;
    std::chrono::steady_clock::time_point started_{};
    int volume_ = 70;
    bool sysvol_ = false;        // wpctl found
    bool sysvol_applied_ = false;
    bool muted_ = false;
    uint32_t revision_ = 1;

    std::shared_ptr<Mailbox> mailbox_;
    std::chrono::steady_clock::time_point last_refresh_{};
    bool refreshed_once_ = false;
};

AudioPlayer& audio_player();

} // namespace mm
