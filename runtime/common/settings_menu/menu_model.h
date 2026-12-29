/* menu_model.h -- the options of the game's "Recomp Options" screen.
 *
 * The launcher owns every option: it writes a description of them (SONIC4_MENU_FILE) each
 * time it starts the game, with what each value means in the settings files and in the
 * runtime. This side knows no option by name. It reads the current values from the same
 * files the launcher reads, and writes only the keys a choice changes back into them.
 * The format is described in docs/RECOMP_OPTIONS.md; no game code in here. */
#ifndef SONIC4_MENU_MODEL_H
#define SONIC4_MENU_MODEL_H

#include <cstdint>
#include <string>
#include <vector>

namespace recomp_menu {

/* One picture of a text, drawn by the launcher with the lettering of the game's textures. */
struct picture {
    int w = 0, h = 0;
    bool colour = false;            /* else white with this alpha */
    std::string packed;
    /* w*h ARGB. False when the data is damaged. */
    bool unpack(std::vector<uint32_t>& argb) const;
};
constexpr float PICTURE_SCALE = 1.5f;       /* picture pixels per unit of the game's 960x720 canvas */
constexpr int PICTURE_MAX_H = 56, PICTURE_MAX_W = 8192;

struct assignment {
    int store = 0;
    std::string table, key, literal;
    char op = '=';                  /* '=' sets, '+' and '-' put a word in a list or take it out */
    bool side = false;              /* written with the value, but says nothing about which value is set */
};

struct value {
    int label = -1, help = -1;      /* a help of its own, or the option's */
    std::vector<assignment> sets;
    std::vector<std::string> env;   /* NAME=VALUE, or -NAME */
};

enum widget { LIST, TOGGLE, LEVEL };

struct option {
    std::string id, group;          /* what has to look at the variables again */
    bool live = false;
    widget kind = LIST;
    int started_with = -1, standard = -1, now = -1;     /* index in values; -1: none of them */
    int label = -1, help = -1;
    std::vector<value> values;
    bool pending() const { return !live && now != started_with; }
};

struct category {
    std::string id;
    int on = -1, off = -1, title = -1, help = -1;
    std::vector<int> options;
};

/* What a store of kind "game" is: values the game itself keeps. */
class game_values {
public:
    virtual ~game_values() = default;
    virtual int get(const std::string& key) = 0;
    virtual void set(const std::string& key, int v) = 0;
};

class model {
public:
    /* False, and an empty model, when there is no file or it is not one of ours. */
    bool load(const std::string& path);
    /* Current values from the settings files: they are shared with the launcher and the overlay's key. */
    void refresh(game_values* game = nullptr);
    /* Applies value `index` of option `at`: variables at once, files on save(). */
    void choose(int at, int index, game_values* game = nullptr);
    void restore(const category& c, game_values* game = nullptr);
    /* The launcher asked for a question before the first graphics option leaves the
     * standard values (Switch): whether this choice is that one. */
    bool leaves_standard(int at, int index, game_values* game = nullptr);
    bool asks() const { return text("defaults_title") >= 0; }
    bool standard() const;
    /* Writes the changed files. False when one could not be written; it stays to be tried again. */
    bool save();
    bool dirty() const;
    bool pending() const;
    int text(const char* key) const;

    std::vector<category> categories;
    std::vector<option> options;
    std::vector<picture> pictures;

private:
    struct store { std::string kind, path, text; bool changed = false; };
    bool load_pictures(const std::string& path);
    int find(const option& o, game_values* game) const;
    void put(int at, int index, game_values* game);
    std::vector<store> stores;
    std::vector<std::pair<std::string, int>> texts;
};

/* The files, exposed for the tests. */
std::string toml_get(const std::string& text, const std::string& table, const std::string& key, bool* found);
std::string toml_set(const std::string& text, const std::string& table, const std::string& key, const std::string& literal);
std::string conf_get(const std::string& text, const std::string& key, bool* found);
std::string conf_set(const std::string& text, const std::string& key, const std::string& value, bool spaced);
std::string list_edit(const std::string& list, const std::string& word, bool add, bool toml);
bool list_has(const std::string& list, const std::string& word);

} // namespace recomp_menu
#endif
