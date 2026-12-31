#include "menu_model.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#endif

#ifdef SONIC4_ABILITIES
extern "C" void sonic4_abilities_reload(void);
#endif
#ifdef SONIC4_CLASSIC_PHYSICS
extern "C" void sonic4_classic_physics_reload(void);
#endif
#ifdef SONIC4_MENU_RUNTIME
extern "C" void trophy_overlay_configure_from_env(void);
extern "C" void gfx_live_reload(void);
extern "C" void glyph_conf_changed(void);
extern "C" void perf_overlay_settings_changed(void);
#endif

namespace recomp_menu {
namespace {

#ifdef _WIN32
std::wstring wide(const std::string& s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring out(n > 0 ? n : 1, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &out[0], n);
    return out;
}
FILE* open_file(const std::string& path, const char* mode) { return _wfopen(wide(path).c_str(), wide(mode).c_str()); }
bool replace_file(const std::string& from, const std::string& to)
{
    return MoveFileExW(wide(from).c_str(), wide(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}
void set_variable(const char* name, const char* value) { _putenv_s(name, value ? value : ""); }
#else
FILE* open_file(const std::string& path, const char* mode) { return fopen(path.c_str(), mode); }
bool replace_file(const std::string& from, const std::string& to)
{
    if (rename(from.c_str(), to.c_str()) == 0) return true;
    /* The Switch's file system does not rename over a file. */
    remove(to.c_str());
    return rename(from.c_str(), to.c_str()) == 0;
}
void set_variable(const char* name, const char* value)
{
    if (value) setenv(name, value, 1);
    else unsetenv(name);
}
#endif

bool read_file(const std::string& path, std::string& out)
{
    out.clear();
    FILE* f = open_file(path, "rb");
    if (!f) return false;
    char block[16384];
    for (size_t n; (n = fread(block, 1, sizeof block, f)) > 0;) out.append(block, n);
    const bool ok = !ferror(f);
    fclose(f);
    return ok;
}

bool write_file(const std::string& path, const std::string& text)
{
    const std::string part = path + ".game.new";
    FILE* f = open_file(part, "wb");
    if (!f) return false;
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = fclose(f) == 0 && ok;
    return ok && replace_file(part, path);
}

std::vector<std::string> split(const std::string& s, char by)
{
    std::vector<std::string> out;
    size_t from = 0;
    for (;;) {
        const size_t to = s.find(by, from);
        out.push_back(s.substr(from, to == std::string::npos ? to : to - from));
        if (to == std::string::npos) return out;
        from = to + 1;
    }
}

std::string trim(const std::string& s)
{
    const char* const blank = " \t\r\n";
    const size_t a = s.find_first_not_of(blank);
    return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(blank) - a + 1);
}

struct span { size_t from = 0, to = 0; };

/* The next line from `at`, without its end; moves `at` past it. */
bool line(const std::string& s, size_t& at, span& out)
{
    if (at >= s.size()) return false;
    const size_t end = s.find('\n', at);
    out = {at, end == std::string::npos ? s.size() : end};
    at = end == std::string::npos ? s.size() : end + 1;
    return true;
}

/* Where the value of a "key = value" line starts, or npos when it is another line. */
size_t value_of(const std::string& s, span l, const std::string& key)
{
    size_t i = s.find_first_not_of(" \t", l.from);
    if (i == std::string::npos || i + key.size() >= l.to || s.compare(i, key.size(), key) != 0) return std::string::npos;
    i = s.find_first_not_of(" \t", i + key.size());
    if (i == std::string::npos || i >= l.to || s[i] != '=') return std::string::npos;
    i++;
    while (i < l.to && (s[i] == ' ' || s[i] == '\t')) i++;
    return i;
}

struct place { bool table = false, key = false; span value; size_t end = 0; };     /* end: of the table's own lines */

place toml_find(const std::string& s, const std::string& table, const std::string& key)
{
    place p;
    p.table = table.empty();
    size_t at = 0;
    span l;
    while (line(s, at, l)) {
        const std::string t = trim(s.substr(l.from, l.to - l.from));
        if (!t.empty() && t[0] == '[') {
            if (p.table) return p;
            p.table = t.compare(0, table.size() + 2, "[" + table + "]") == 0;
            p.end = at;
            continue;
        }
        if (!p.table) continue;
        if (!t.empty()) p.end = at;
        const size_t v = value_of(s, l, key);
        if (v == std::string::npos) continue;
        size_t to = l.to;
        if (s[v] == '[' && s.substr(v, to - v).find(']') == std::string::npos) {    /* a list over several lines */
            to = s.find(']', v);
            if (to == std::string::npos) return p;
            to++;
        }
        while (to > v && strchr(" \t\r", s[to - 1])) to--;
        p.key = true;
        p.value = {v, to};
        return p;
    }
    return p;
}

std::string bare(const std::string& s)
{
    std::string t = trim(s);
    if (t.size() >= 2 && (t[0] == '"' || t[0] == '\'') && t.back() == t[0]) t = t.substr(1, t.size() - 2);
    return t;
}

std::vector<std::string> words(const std::string& list)
{
    std::string t = trim(list);
    if (!t.empty() && t[0] == '[') t = t.substr(1, t.rfind(']') == std::string::npos ? t.size() : t.rfind(']') - 1);
    std::vector<std::string> out;
    for (const std::string& w : split(t, ',')) if (!bare(w).empty()) out.push_back(bare(w));
    return out;
}

bool number(const std::string& s, int& out)
{
    char* end = nullptr;
    const long v = strtol(s.c_str(), &end, 10);
    if (s.empty() || *end || v < -1 || v > 1000000) return false;
    out = (int)v;
    return true;
}

} // namespace

/* ---- files --------------------------------------------------------------- */

std::string toml_get(const std::string& text, const std::string& table, const std::string& key, bool* found)
{
    const place p = toml_find(text, table, key);
    *found = p.key;
    return p.key ? trim(text.substr(p.value.from, p.value.to - p.value.from)) : std::string();
}

std::string toml_set(const std::string& text, const std::string& table, const std::string& key, const std::string& literal)
{
    const place p = toml_find(text, table, key);
    if (p.key) return text.substr(0, p.value.from) + literal + text.substr(p.value.to);
    const std::string row = key + " = " + literal + "\n";
    if (p.table) {
        const bool cut = p.end && text[p.end - 1] != '\n';
        return text.substr(0, p.end) + (cut ? "\n" : "") + row + text.substr(p.end);
    }
    const bool cut = !text.empty() && text.back() != '\n';
    return text + (cut ? "\n" : "") + "\n[" + table + "]\n" + row;
}

std::string conf_get(const std::string& text, const std::string& key, bool* found)
{
    std::string out;
    *found = false;
    size_t at = 0;
    span l;
    while (line(text, at, l)) {
        const size_t v = value_of(text, l, key);
        if (v == std::string::npos) continue;
        out = trim(text.substr(v, l.to - v));       /* the last one counts, as for whoever reads it */
        *found = true;
    }
    return out;
}

std::string conf_set(const std::string& text, const std::string& key, const std::string& value, bool spaced)
{
    std::string out;
    bool done = false;
    size_t at = 0;
    span l;
    while (line(text, at, l)) {
        const size_t v = value_of(text, l, key);
        if (v == std::string::npos) out += text.substr(l.from, l.to - l.from) + "\n";
        else if (!done) { out += text.substr(l.from, v - l.from) + value + "\n"; done = true; }
    }
    if (!done) out += key + (spaced ? " = " : "=") + value + "\n";
    return out;
}

bool list_has(const std::string& list, const std::string& word)
{
    for (const std::string& w : words(list)) if (w == word) return true;
    return false;
}

std::string list_edit(const std::string& list, const std::string& word, bool add, bool toml)
{
    std::vector<std::string> all;
    for (const std::string& w : words(list)) if (w != word) all.push_back(w);
    if (add) all.push_back(word);
    std::string out;
    for (const std::string& w : all) out += (out.empty() ? "" : toml ? ", " : ",") + (toml ? "\"" + w + "\"" : w);
    return toml ? "[" + out + "]" : out;
}

/* ---- pictures ------------------------------------------------------------ */

bool picture::unpack(std::vector<uint32_t>& argb) const
{
    const size_t count = (size_t)w * h, planes = colour ? 4 : 1;
    std::vector<uint8_t> raw;
    raw.reserve(count * planes);
    for (size_t i = 0; i < packed.size() && raw.size() < count * planes;) {
        const uint8_t n = (uint8_t)packed[i++];
        if (n < 128) {                              /* n+1 bytes as they are */
            if (packed.size() - i < (size_t)n + 1) return false;
            raw.insert(raw.end(), packed.begin() + i, packed.begin() + i + n + 1);
            i += n + 1;
        } else {                                    /* one byte n-126 times */
            if (i >= packed.size()) return false;
            raw.insert(raw.end(), n - 126, (uint8_t)packed[i++]);
        }
    }
    if (raw.size() != count * planes) return false;
    argb.resize(count);
    for (size_t i = 0; i < count; i++)
        argb[i] = !colour ? (uint32_t)raw[i] << 24 | 0xffffff
                          : (uint32_t)raw[i] << 24 | (uint32_t)raw[count + i] << 16 | (uint32_t)raw[2 * count + i] << 8 | raw[3 * count + i];
    return true;
}

/* "S4MT", count, then { u16 width, u16 height, u8 colour, u8 0, u32 bytes } and the bytes, little endian. */
bool model::load_pictures(const std::string& path)
{
    std::string f;
    if (!read_file(path, f) || f.size() < 8 || f.compare(0, 4, "S4MT") != 0) return false;
    const auto u = [&](size_t at, int n) { uint32_t v = 0; while (n--) v = v << 8 | (uint8_t)f[at + n]; return v; };
    const uint32_t count = u(4, 4);
    size_t at = 8;
    if (count > 20000) return false;
    for (uint32_t i = 0; i < count; i++) {
        if (f.size() - at < 10) return false;
        picture p;
        p.w = (int)u(at, 2); p.h = (int)u(at + 2, 2); p.colour = u(at + 4, 1) != 0;
        const uint32_t bytes = u(at + 6, 4);
        at += 10;
        if (f.size() - at < bytes || p.w < 1 || p.w > PICTURE_MAX_W || p.h < 1 || p.h > PICTURE_MAX_H) return false;
        p.packed = f.substr(at, bytes);
        at += bytes;
        pictures.push_back(std::move(p));
    }
    return true;
}

/* ---- description --------------------------------------------------------- */

bool model::load(const std::string& path)
{
    *this = model();
    std::string file;
    if (path.empty() || !read_file(path, file)) return false;
    const std::vector<std::string> rows = split(file, '\n');
    bool ok = !rows.empty() && trim(rows[0]) == "S4MENU\t1" && load_pictures(path + ".tex");
    if (!ok) fprintf(stderr, "[menu] the description of the recomp options cannot be read\n");
    /* A picture that is not there is a text that is not shown, never a crash. */
    const auto image = [&](const std::string& s) { int n; return number(s, n) && n < (int)pictures.size() ? n : -1; };
    for (size_t i = 1; ok && i < rows.size(); i++) {
        std::string row = rows[i];
        if (!row.empty() && row.back() == '\r') row.pop_back();
        if (row.empty() || row[0] == '#') continue;
        const std::vector<std::string> f = split(row, '\t');
        const std::string& k = f[0];
        if (k == "S" && f.size() == 3) {
            stores.push_back({f[1], f[2], "", false});
        } else if (k == "T" && f.size() == 3) {
            texts.push_back({f[1], image(f[2])});
        } else if (k == "C" && f.size() == 6) {
            category c;
            c.id = f[1]; c.on = image(f[2]); c.off = image(f[3]); c.title = image(f[4]); c.help = image(f[5]);
            categories.push_back(c);
        } else if (k == "O" && f.size() == 9 && !categories.empty()) {
            option o;
            o.id = f[1];
            o.live = f[2] == "live";
            o.kind = f[3] == "toggle" ? TOGGLE : f[3] == "level" ? LEVEL : LIST;
            o.group = f[4];
            ok = number(f[5], o.started_with) && number(f[6], o.standard);
            o.label = image(f[7]); o.help = image(f[8]);
            categories.back().options.push_back((int)options.size());
            options.push_back(o);
        } else if (k == "V" && f.size() == 5 && !options.empty()) {
            value v;
            v.label = image(f[1]); v.help = image(f[2]);
            for (std::string s : split(f[3], '\x1f')) {
                if (s.empty()) continue;
                assignment a;
                a.side = s[0] == '!';
                if (a.side) s.erase(0, 1);
                const size_t eq = s.find('=');
                const std::vector<std::string> where = split(s.substr(0, eq), ':');
                ok = ok && eq != std::string::npos && where.size() == 3 && number(where[0], a.store) && a.store < (int)stores.size();
                if (!ok) break;
                a.table = where[1]; a.key = where[2]; a.literal = s.substr(eq + 1);
                if (!a.key.empty() && (a.key.back() == '+' || a.key.back() == '-')) { a.op = a.key.back(); a.key.pop_back(); }
                v.sets.push_back(a);
            }
            for (const std::string& e : split(f[4], '\x1f')) if (!e.empty()) v.env.push_back(e);
            options.back().values.push_back(v);
        } else {
            ok = false;
        }
        if (!ok) fprintf(stderr, "[menu] line %u of the description is wrong\n", (unsigned)i + 1);
    }
    for (option& o : options) {
        const int n = (int)o.values.size();
        ok = ok && n > 0 && (o.kind != TOGGLE || n == 2);
        if (o.started_with >= n) o.started_with = -1;
        if (o.standard >= n) o.standard = -1;
    }
    if (!ok || options.empty()) { *this = model(); return false; }
    return true;
}

int model::text(const char* key) const
{
    for (const auto& t : texts) if (t.first == key) return t.second;
    return -1;
}

/* ---- values -------------------------------------------------------------- */

int model::find(const option& o, game_values* game) const
{
    bool any = false;                               /* one of its keys is in a file */
    for (size_t i = 0; i < o.values.size(); i++) {
        bool match = !o.values[i].sets.empty();
        for (const assignment& a : o.values[i].sets) {
            if (a.side) continue;
            const store& s = stores[a.store];
            bool found = false;
            std::string now;
            if (s.kind == "game") { found = game != nullptr; if (found) now = std::to_string(game->get(a.key)); }
            else now = s.kind == "toml" ? toml_get(s.text, a.table, a.key, &found) : conf_get(s.text, a.key, &found);
            any = any || found;
            match = match && found
                 && (a.op == '=' ? bare(now) == bare(a.literal) : list_has(now, a.literal) == (a.op == '+'));
        }
        if (match) return (int)i;
    }
    return any ? -1 : o.standard;                   /* a setting older than the file has its default */
}

void model::refresh(game_values* game)
{
    for (store& s : stores) if (s.kind != "game" && !s.changed) read_file(s.path, s.text);
    for (option& o : options) o.now = find(o, game);
}

/* The value in the texts of the files, and what every option then is. */
void model::put(int at, int index, game_values* game)
{
    for (const assignment& a : options[at].values[index].sets) {
        store& s = stores[a.store];
        if (s.kind == "game") {
            int n;
            if (game && number(a.literal, n)) game->set(a.key, n);
            continue;
        }
        if (!s.changed) read_file(s.path, s.text);      /* the launcher may have written it since */
        const bool toml = s.kind == "toml";
        std::string to = a.literal;
        if (a.op != '=') {
            bool found;
            to = list_edit(toml ? toml_get(s.text, a.table, a.key, &found) : conf_get(s.text, a.key, &found), a.literal, a.op == '+', toml);
        }
        const std::string text = toml ? toml_set(s.text, a.table, a.key, to) : conf_set(s.text, a.key, to, s.kind == "conf");
        s.changed = s.changed || text != s.text;
        s.text = text;
    }
    for (option& o : options) o.now = find(o, game);    /* a preset moves other options too */
}

void model::choose(int at, int index, game_values* game)
{
    if (at < 0 || at >= (int)options.size() || index < 0 || index >= (int)options[at].values.size()) return;
    const option& o = options[at];
    const value& v = o.values[index];
    put(at, index, game);
    if (o.group == "graphics") {                        /* the renderer looks at the file */
        save();
#ifdef SONIC4_MENU_RUNTIME
        gfx_live_reload();
#endif
    }
    if (o.live) {
        for (const std::string& e : v.env) {
            const size_t eq = e.find('=');
            if (e[0] == '-') set_variable(e.c_str() + 1, nullptr);
            else if (eq != std::string::npos) set_variable(e.substr(0, eq).c_str(), e.c_str() + eq + 1);
        }
#ifdef SONIC4_MENU_RUNTIME
        if (o.group == "trophies") trophy_overlay_configure_from_env();
#endif
#ifdef SONIC4_ABILITIES
        if (o.group == "abilities") sonic4_abilities_reload();
#endif
#ifdef SONIC4_CLASSIC_PHYSICS
        if (o.group == "physics") sonic4_classic_physics_reload();
#endif
    }
}

bool model::standard() const
{
    for (const option& o : options)
        if (o.group == "graphics" && o.id != "preset" && o.now != o.standard) return false;
    return true;
}

bool model::leaves_standard(int at, int index, game_values* game)
{
    if (!asks() || at < 0 || at >= (int)options.size() || options[at].group != "graphics" || !standard()) return false;
    if (index < 0 || index >= (int)options[at].values.size()) return false;
    const std::vector<store> files = stores;
    put(at, index, game);
    const bool leaves = !standard();
    stores = files;
    for (option& o : options) o.now = find(o, game);
    return leaves;
}

void model::restore(const category& c, game_values* game)
{
    /* Twice: an option on its own turns the preset into "custom", and the preset comes first. */
    for (int pass = 0; pass < 2; pass++)
        for (int i : c.options)
            if (options[i].standard >= 0 && options[i].now != options[i].standard) choose(i, options[i].standard, game);
}

bool model::save()
{
    bool ok = true, wrote = false;
    for (store& s : stores) {
        if (!s.changed) continue;
        if (write_file(s.path, s.text)) { s.changed = false; wrote = true; }
        else { ok = false; fprintf(stderr, "[menu] a settings file could not be written\n"); }
    }
#ifdef SONIC4_MENU_RUNTIME
    /* Not every system looks at these files again, or can tell a new one from the old. */
    if (wrote) { glyph_conf_changed(); perf_overlay_settings_changed(); }
#else
    (void)wrote;
#endif
    return ok;
}

bool model::dirty() const
{
    for (const store& s : stores) if (s.changed) return true;
    return false;
}

bool model::pending() const
{
    for (const option& o : options) if (o.pending()) return true;
    return false;
}

} // namespace recomp_menu
