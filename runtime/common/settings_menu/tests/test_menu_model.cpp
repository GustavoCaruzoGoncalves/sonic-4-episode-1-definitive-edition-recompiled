/* The options screen's data: the settings files keep everything they do not own, a choice
 * survives being read again, and a damaged description gives no menu instead of a crash. */
#include "menu_model.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace recomp_menu;

static int g_failed;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); g_failed++; } } while (0)

static void put(const std::string& path, const std::string& text)
{
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { perror(path.c_str()); exit(1); }
    fwrite(text.data(), 1, text.size(), f);
    fclose(f);
}

static std::string get(const std::string& path)
{
    std::string s;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        for (int c; (c = fgetc(f)) != EOF;) s += (char)c;
        fclose(f);
    }
    return s;
}

static void files()
{
    bool found;
    const std::string t = "version = 1\r\nname = \"a = b\"\r\n\r\n[video]\r\nmode = \"Old\"\r\n\r\n[video.more]\r\nmode = \"Inner\"\r\n";
    CHECK(toml_get(t, "video", "mode", &found) == "\"Old\"" && found);
    CHECK(toml_get(t, "video.more", "mode", &found) == "\"Inner\"" && found);
    CHECK(toml_get(t, "", "version", &found) == "1" && found);
    toml_get(t, "", "mode", &found); CHECK(!found);
    toml_get(t, "video", "mod", &found); CHECK(!found);
    std::string u = toml_set(t, "video", "mode", "\"New\"");
    CHECK(toml_get(u, "video", "mode", &found) == "\"New\"" && toml_get(u, "video.more", "mode", &found) == "\"Inner\"");
    CHECK(u.size() == t.size() && u.find("name = \"a = b\"\r\n") != std::string::npos);
    u = toml_set(t, "video", "size", "3");
    CHECK(toml_get(u, "video", "size", &found) == "3" && toml_get(u, "video.more", "mode", &found) == "\"Inner\"");
    u = toml_set("a = 1", "new", "b", "true");
    CHECK(toml_get(u, "new", "b", &found) == "true" && toml_get(u, "", "a", &found) == "1");
    const std::string many = "[g]\nlist = [\n    \"x\",\n    \"y\",\n]\nnext = 2\n";
    CHECK(list_has(toml_get(many, "g", "list", &found), "y"));
    u = toml_set(many, "g", "list", list_edit(toml_get(many, "g", "list", &found), "x", false, true));
    CHECK(toml_get(u, "g", "list", &found) == "[\"y\"]" && toml_get(u, "g", "next", &found) == "2");
    CHECK(list_edit("[]", "z", true, true) == "[\"z\"]" && list_edit("fps,cpu", "fps", false, false) == "cpu");

    CHECK(conf_get("a = 1\n# a = 3\na = 2\n", "a", &found) == "2");
    CHECK(conf_set("a = 1\nb = 2\na = 3\n", "a", "9", true) == "a = 9\nb = 2\n");
    CHECK(conf_set("", "a", "9", false) == "a=9\n" && conf_set("x = 1", "a", "9", true) == "x = 1\na = 9\n");
}

static std::string le(unsigned v, int n) { std::string s; while (n--) { s += (char)v; v >>= 8; } return s; }

static std::string picture_file()
{
    /* 4x1, white: one byte as it is, then three times the same. */
    const std::string packed = std::string("\x00\x10", 2) + "\x81\xff";
    std::string f = "S4MT" + le(1, 4) + le(4, 2) + le(1, 2) + le(0, 1) + le(0, 1) + le((unsigned)packed.size(), 4) + packed;
    return f;
}

struct fake_game : game_values {
    int music = 7;
    int get(const std::string&) override { return music; }
    void set(const std::string&, int v) override { music = v; }
};

int main(int argc, char** argv)
{
    files();
    const std::string dir = argc > 1 ? std::string(argv[1]) + "/" : "";
    const std::string toml = dir + "menu_test.toml", conf = dir + "menu_test.conf", menu = dir + "menu_test.tsv";
    const std::string before = "[g]\nmode = \"Slow\"\nother = 5\nmine = [\"A\"]\n";
    put(toml, before);
    put(conf, "show = fps,cpu\n");
    put(menu + ".tex", picture_file());
    const std::string text =
        "S4MENU\t1\nT\tdefaults_title\t0\nS\ttoml\t" + toml + "\nS\tconf\t" + conf + "\nS\tgame\t-\nT\ttitle\t0\nT\tgone\t5\n"
        "C\tone\t0\t0\t0\t0\n"
        "O\tmode\tlive\tlist\tgraphics\t0\t1\t0\t0\n"
        "V\t0\t-1\t0:g:mode=\"Slow\"\x1f!0:g:mine+=mode\t-MENU_TEST\n"
        "V\t0\t-1\t0:g:mode=\"Fast\"\x1f!0:g:mine+=mode\tMENU_TEST=1\n"
        "O\tsize\trestart\ttoggle\tnone\t0\t0\t0\t0\n"
        "V\t0\t-1\t0:g:size=1\t\nV\t0\t-1\t0:g:size=2\t\n"
        "O\tcpu\tlive\ttoggle\tnone\t1\t1\t0\t0\n"
        "V\t0\t-1\t1::show-=cpu\t\nV\t0\t-1\t1::show+=cpu\t\n"
        "O\tmusic\tlive\tlevel\tnone\t-1\t-1\t0\t0\n"
        "V\t0\t-1\t2::music=0\t\nV\t0\t-1\t2::music=7\t\nV\t0\t-1\t2::music=10\t\n";
    put(menu, text);

    model m;
    fake_game game;
    CHECK(m.load(menu));
    CHECK(m.text("title") == 0 && m.text("gone") == -1 && m.text("none") == -1);
    std::vector<uint32_t> px;
    CHECK(m.pictures.size() == 1 && m.pictures[0].unpack(px) && px.size() == 4 && px[0] == 0x10ffffff && px[3] == 0xffffffff);
    m.refresh(&game);
    CHECK(m.options.size() == 4 && m.options[0].now == 0 && m.options[2].now == 1 && m.options[3].now == 1);
    CHECK(m.options[1].now == 0);                       /* not in the file yet: its default */
    CHECK(!m.pending() && !m.dirty());

    CHECK(m.asks() && !m.standard() && !m.leaves_standard(0, 1, &game));
    m.choose(0, 1, &game);
    CHECK(m.standard() && m.leaves_standard(0, 0, &game) && m.options[0].now == 1 && !m.leaves_standard(1, 1, &game));
    CHECK(m.options[0].now == 1 && !m.pending() && getenv("MENU_TEST") && !strcmp(getenv("MENU_TEST"), "1"));
    m.choose(1, 1, &game);
    CHECK(m.pending() && m.options[1].pending());
    m.choose(2, 0, &game);
    m.choose(3, 2, &game);
    CHECK(game.music == 10 && m.options[3].now == 2 && m.options[2].now == 0);
    CHECK(get(conf) == "show = fps,cpu\n");              /* nothing before save(), but what the renderer reads */
    CHECK(m.save() && !m.dirty());
    CHECK(get(toml) == "[g]\nmode = \"Fast\"\nother = 5\nmine = [\"A\", \"mode\"]\nsize = 2\n");
    CHECK(get(conf) == "show = fps\n");

    /* The launcher writes meanwhile: what it wrote is kept. */
    put(toml, "[g]\nmode = \"Fast\"\nother = 6\nmine = []\nsize = 2\n");
    m.choose(1, 0, &game);
    CHECK(!m.pending() && m.save() && get(toml).find("other = 6") != std::string::npos);
    m.choose(0, 0, &game);
    CHECK(!getenv("MENU_TEST") || !*getenv("MENU_TEST"));
    m.restore(m.categories[0], &game);
    CHECK(m.options[0].now == 1 && m.options[2].now == 1);
    m.choose(99, 0, &game); m.choose(0, 99, &game); m.choose(-1, -1, &game);

    /* A value nobody offers is shown as such, not replaced. */
    put(toml, "[g]\nmode = \"Strange\"\n");
    model again;
    CHECK(again.load(menu));
    again.refresh();
    CHECK(again.options[0].now == -1 && !again.dirty());

    /* Every cut of the two files: no menu or a menu, never a crash. */
    const std::string tex = picture_file();
    for (size_t n = 0; n < text.size(); n++) { put(menu, text.substr(0, n)); model x; if (x.load(menu)) { x.refresh(&game); } }
    put(menu, text);
    for (size_t n = 0; n < tex.size(); n++) {
        put(menu + ".tex", tex.substr(0, n));
        model x;
        CHECK(!x.load(menu) && x.options.empty());
    }
    std::string bad = tex;
    bad[8] = 5;                                         /* wider than its data */
    put(menu + ".tex", bad);
    model x;
    CHECK(x.load(menu) && !x.pictures[0].unpack(px));
    CHECK(!x.load(dir + "menu_test.none") && !x.load(""));

    for (const std::string& f : {toml, conf, menu, menu + ".tex"}) remove(f.c_str());
    if (!g_failed) puts("menu_model: ok");
    return g_failed != 0;
}
