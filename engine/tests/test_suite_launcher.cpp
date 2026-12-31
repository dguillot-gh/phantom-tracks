#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "ntr/runtime.hpp"
#include "pc_updater.hpp"
#include "renderer_choice.hpp"
#include "suite_settings.hpp"

namespace fs = std::filesystem;

static void test_updater() {
    using namespace ntr::updater;
    assert(clean_version("v0.1.0-pre1 (abc1234)") == "0.1.0-pre1");
    assert(clean_version("v0.2.0-dirty") == "0.2.0");
    assert(compare_versions("0.1.0-pre1", "0.1.0-pre2") < 0);
    assert(compare_versions("0.1.0-pre2", "0.1.0") < 0);
    assert(compare_versions("0.1.2", clean_version("v0.2.0-test (11d0a8b)")) < 0);  // (a test build: no way back)
    assert(compare_versions("0.2.0", clean_version("v0.2.0-test (11d0a8b)")) > 0);
    assert(compare_versions("0.2.0", "0.1.9") > 0);
    assert(compare_versions("0.1.0", "0.1.0") == 0);

    const std::string json = R"([
      {"tag_name":"ph-v9.9.9","prerelease":false,"draft":false,"html_url":"https://x/ph","assets":[{"name":"PhantomTracks-windows.zip","browser_download_url":"https://x/ph.zip","size":100}]},
      {"tag_name":"suite-v0.1.0-pre2","prerelease":true,"draft":false,"html_url":"https://x/pre2","assets":[{"name":"PhantomTracks-windows.zip","browser_download_url":"https://x/pre2.zip","size":100},{"name":"PhantomTracks-x86_64.AppImage","browser_download_url":"https://x/pre2.AppImage","size":200}]},
      {"tag_name":"suite-v0.2.0","prerelease":false,"draft":true,"html_url":"https://x/draft","assets":[{"name":"PhantomTracks-windows.zip","browser_download_url":"https://x/draft.zip","size":100}]},
      {"tag_name":"suite-v0.1.0","prerelease":false,"draft":false,"html_url":"https://x/rel","assets":[{"name":"PhantomTracks-windows.zip","browser_download_url":"https://x/rel.zip","size":100},{"name":"PhantomTracks-x86_64.AppImage","browser_download_url":"https://x/rel.AppImage","size":200}]}
    ])";

    // Prerelease build sees prerelease + stable (and prefers newer stable 0.1.0 over 0.1.0-pre2)
    auto r_pre = find_release(json, "v0.1.0-pre1 (deadbeef)", Platform::Windows);
    assert(r_pre.has_value());
    assert(r_pre->tag == "suite-v0.1.0");
    assert(r_pre->asset_name == "PhantomTracks-windows.zip");

    // Stable build ignores prereleases and drafts
    auto r_stable = find_release(json, "v0.1.0 (deadbeef)", Platform::Windows);
    assert(!r_stable.has_value());

    // Linux selects AppImage
    auto r_lin = find_release(json, "v0.1.0-pre1", Platform::Linux);
    assert(r_lin.has_value());
    assert(r_lin->asset_name == "PhantomTracks-x86_64.AppImage");

    // macOS selects .dmg or macos .zip
    const std::string json_mac = R"([
      {"tag_name":"suite-v0.1.2","prerelease":false,"draft":false,"html_url":"https://x/m","assets":[{"name":"PhantomTracks-macos.dmg","browser_download_url":"https://x/m.dmg","size":300},{"name":"PhantomTracks.exe","browser_download_url":"https://x/m.exe","size":400}]},
      {"tag_name":"suite-v0.1.1","prerelease":false,"draft":false,"html_url":"https://x/m1","assets":[{"name":"PhantomTracks-macos-arm64.zip","browser_download_url":"https://x/m1.zip","size":250}]}
    ])";
    auto r_mac = find_release(json_mac, "v0.1.0", Platform::MacOS);
    assert(r_mac.has_value());
    assert(r_mac->asset_name == "PhantomTracks-macos.dmg");
    assert(r_mac->version == "0.1.2");
    const std::string json_mac_zip = R"([
      {"tag_name":"suite-v0.1.1","prerelease":false,"draft":false,"html_url":"https://x/m1","assets":[{"name":"PhantomTracks-macos-arm64.zip","browser_download_url":"https://x/m1.zip","size":250}]}
    ])";
    auto r_mac_z = find_release(json_mac_zip, "v0.1.0", Platform::MacOS);
    assert(r_mac_z.has_value());
    assert(r_mac_z->asset_name == "PhantomTracks-macos-arm64.zip");

    // The one-file Windows release: PhantomTracks.exe, chosen over a zip in the same release
    const std::string json_exe = R"([
      {"tag_name":"suite-v0.1.1","prerelease":false,"draft":false,"html_url":"https://x/r","assets":[{"name":"PhantomTracks-windows.zip","browser_download_url":"https://x/r.zip","size":100},{"name":"PhantomTracks.exe","browser_download_url":"https://x/r.exe","size":300},{"name":"PhantomTracks.apk","browser_download_url":"https://x/r.apk","size":400}]}
    ])";
    auto r_exe = find_release(json_exe, "v0.1.0 (deadbeef)", Platform::Windows);
    assert(r_exe.has_value());
    assert(r_exe->asset_name == "PhantomTracks.exe");
    auto r_exe_lin = find_release(json_exe, "v0.1.0", Platform::Linux);
    assert(!r_exe_lin.has_value());  // (no AppImage in that release; never the .exe or .apk)
    auto r_exe_mac = find_release(json_exe, "v0.1.0", Platform::MacOS);
    assert(!r_exe_mac.has_value());  // (no .dmg or macos .zip in that release; never the .exe or .apk)

    assert(sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    assert(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    assert(sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
           "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    assert(sha256_hex(std::string(1000, 'a')) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
    const std::string sums =
        "1111111111111111111111111111111111111111111111111111111111111111  PhantomTracks.apk\r\n"
        "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD *dist/PhantomTracks-windows.zip\n";
    assert(expected_sha256(sums, "PhantomTracks-windows.zip") ==
           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    assert(expected_sha256(sums, "PhantomTracks-x86_64.AppImage").empty());
}

static void test_suite_settings() {
    using namespace ntr::suite_cfg;
    std::error_code ec;
    const fs::path tmp = fs::temp_directory_path() / "pt_suite_cfg_test";
    fs::remove_all(tmp, ec);
    const fs::path shared = tmp / "shared.ini";
    const fs::path ph = tmp / "games" / "ph" / "settings.ini";
    const fs::path st = tmp / "games" / "st" / "settings.ini";
    const std::vector<fs::path> games = {ph, st};

    // Scope 0 writes shared.ini and propagates to both games
    write_scoped_key(shared, games, 0, "renderer", "compute");
    assert(merged_for_game(shared, ph)["renderer"] == "compute");
    assert(merged_for_game(shared, st)["renderer"] == "compute");

    // Scope 2 overrides ST only
    write_scoped_key(shared, games, 2, "renderer", "opengl");
    assert(merged_for_game(shared, ph)["renderer"] == "compute");
    assert(merged_for_game(shared, st)["renderer"] == "opengl");
    assert(load_ini(shared)["renderer"] == "compute");

    // Scope 0 update propagates to PH (which matched old shared), but preserves ST's override
    write_scoped_key(shared, games, 0, "renderer", "software");
    assert(merged_for_game(shared, ph)["renderer"] == "software");
    assert(merged_for_game(shared, st)["renderer"] == "opengl");

    // Restore defaults on ST resets ST back to shared.ini ("software")
    restore_scoped_keys(shared, games, 2, {{"renderer", "compute"}});
    assert(merged_for_game(shared, st)["renderer"] == "software");

    // Games write every key: before shared.ini has a key, a game's own value is not an override
    {
        std::map<std::string, std::string> g = {{"scale", "2"}};
        save_ini(ph, g);
        save_ini(st, g);
        write_scoped_key(shared, games, 0, "scale", "6");
        assert(merged_for_game(shared, ph)["scale"] == "6");
        assert(merged_for_game(shared, st)["scale"] == "6");
    }
    // PH saves the OpenGL renderer as "gpu", the launcher as "opengl": the same value, not an override
    write_scoped_key(shared, games, 0, "renderer", "opengl");
    {
        auto g = load_ini(ph);
        g["renderer"] = "gpu";
        save_ini(ph, g);
    }
    write_scoped_key(shared, games, 0, "renderer", "compute");
    assert(merged_for_game(shared, ph)["renderer"] == "compute");

    // Phase 0 shared graphics & PH enhancement keys: default "0", scoped override, and restore defaults
    const std::vector<std::pair<std::string, std::string>> gfx_defs = {
        {"tex_filter", "0"}, {"frame_rate", "0"},
    };
    const std::vector<std::pair<std::string, std::string>> ph_enh_defs = {
        {"sail_speed", "0"}, {"sea_cam_invert", "0"}, {"fishing_assist", "0"}, {"auto_hourglass", "0"},
        {"free_cam", "0"}, {"rumble", "0"},
        {"action_prompt", "0"},
        {"prompt_style", "0"},
        {"goron_direct", "0"},
    };
    restore_scoped_keys(shared, games, 0, gfx_defs);
    restore_scoped_keys(shared, games, 0, ph_enh_defs);
    restore_scoped_keys(shared, games, 0, {{"auto_puzzles", "0"}});  // (off by default)
    assert(merged_for_game(shared, ph)["auto_puzzles"] == "0");
    write_scoped_key(shared, games, 1, "auto_puzzles", "1");
    assert(merged_for_game(shared, ph)["auto_puzzles"] == "1");
    for (const auto& [k, def_v] : gfx_defs) {
        (void)k;
        (void)def_v;
        assert(def_v == "0");
        assert(merged_for_game(shared, ph)[k] == "0");
        assert(merged_for_game(shared, st)[k] == "0");
    }
    // Spirit Tracks' Train speed: its own, back to Normal with the rest
    write_scoped_key(shared, games, 2, "train_speed", "2");
    assert(merged_for_game(shared, st)["train_speed"] == "2");
    restore_scoped_keys(shared, games, 2, {{"train_speed", "0"}});
    assert(merged_for_game(shared, st)["train_speed"] == "0");
    for (const auto& [k, def_v] : ph_enh_defs) {
        (void)k;
        (void)def_v;
        assert(def_v == "0");
        assert(merged_for_game(shared, ph)[k] == "0");
    }

    // Override tex_filter & frame_rate on PH (scope 1) and sail_speed on PH; ST stays at "0"
    write_scoped_key(shared, games, 1, "tex_filter", "5");
    write_scoped_key(shared, games, 1, "frame_rate", "3");
    write_scoped_key(shared, games, 1, "sail_speed", "2");
    write_scoped_key(shared, games, 1, "free_cam", "1");
    assert(merged_for_game(shared, ph)["tex_filter"] == "5");
    assert(merged_for_game(shared, ph)["frame_rate"] == "3");
    assert(merged_for_game(shared, ph)["sail_speed"] == "2");
    assert(merged_for_game(shared, ph)["free_cam"] == "1");
    assert(merged_for_game(shared, st)["tex_filter"] == "0");
    assert(merged_for_game(shared, st)["frame_rate"] == "0");

    // Updating scope 0 propagates to ST (still matching old "0"), while preserving PH's override
    write_scoped_key(shared, games, 0, "tex_filter", "2");
    assert(merged_for_game(shared, st)["tex_filter"] == "2");
    assert(merged_for_game(shared, ph)["tex_filter"] == "5");

    // Restore defaults on PH (scope 1) resets PH back to shared.ini values; restore on scope 0 resets all to "0"
    restore_scoped_keys(shared, games, 1, gfx_defs);
    assert(merged_for_game(shared, ph)["tex_filter"] == "2");
    assert(merged_for_game(shared, ph)["frame_rate"] == "0");
    restore_scoped_keys(shared, games, 0, gfx_defs);
    restore_scoped_keys(shared, games, 0, ph_enh_defs);
    assert(merged_for_game(shared, ph)["tex_filter"] == "0");
    assert(merged_for_game(shared, ph)["sail_speed"] == "0");
    assert(merged_for_game(shared, ph)["free_cam"] == "0");
    assert(merged_for_game(shared, st)["tex_filter"] == "0");

    // Saved beside the file and moved into place: no leftover, and what cannot be written leaves the old settings.
    const auto before = load_ini(ph);
    assert(!before.empty() && !fs::exists(ph.string() + ".tmp"));
    fs::create_directories(ph.string() + ".tmp");  // (a folder of that name: the first step fails)
    save_ini(ph, {{"scale", "9"}});
    assert(load_ini(ph) == before);
    fs::remove_all(ph.string() + ".tmp", ec);
    save_ini(ph, {{"scale", "9"}});
    assert(load_ini(ph).size() == 1 && load_ini(ph)["scale"] == "9" && !fs::exists(ph.string() + ".tmp"));

    fs::remove_all(tmp, ec);
}

// The renderer setting: Software or OpenGL in settings.ini, Compute for one run only, and the fallback order.
static void test_renderer_choice() {
    using namespace ntr::renderer_choice;
    using ntr::Renderer;
    // settings.ini / the launcher: the old default "compute" reads as OpenGL; "gpu" and "opengl" are OpenGL.
    for (const char* v : {"compute", "gpu", "opengl"}) {
        const Choice c = from_setting(v);
        assert(c.gpu && !c.compute);
    }
    assert(!from_setting("software").gpu);
    // A game writes it back without Compute, in its own spelling.
    assert(std::string(to_setting(from_setting("compute"), "gpu")) == "gpu");
    assert(std::string(to_setting(from_setting("compute"), "opengl")) == "opengl");
    assert(std::string(to_setting({true, true}, "opengl")) == "opengl");  // (a --renderer compute run)
    assert(std::string(to_setting(from_setting("software"), "gpu")) == "software");
    // --renderer: Compute only from here (developers); an unknown or missing value keeps the setting.
    const Choice soft{false, false};
    assert(from_arg("compute", soft).gpu && from_arg("compute", soft).compute);
    assert(from_arg("gpu", soft).gpu && !from_arg("gpu", soft).compute);
    assert(from_arg("opengl", soft).gpu && !from_arg("opengl", soft).compute);
    assert(from_arg("metal", soft).gpu && !from_arg("metal", soft).compute);
    assert(!from_arg("software", {true, true}).gpu);
    assert(!from_arg("", soft).gpu && !from_arg("vulkan", soft).gpu);
    // Fallback: Compute -> OpenGL -> Software, which stays.
    static_assert(ntr::fallback_renderer(Renderer::Compute) == Renderer::OpenGL);
    static_assert(ntr::fallback_renderer(Renderer::OpenGL) == Renderer::Software);
    static_assert(ntr::fallback_renderer(Renderer::Software) == Renderer::Software);
    assert(std::string(fallback_note(false)) == std::string(kGpuName) + " could not start: using Software");
    assert(std::string(fallback_note(true)) == std::string("Compute could not start: using ") + kGpuName);
}

int main() {
    test_updater();
    test_suite_settings();
    test_renderer_choice();
    std::puts("test_suite_launcher: ok");
    return 0;
}
