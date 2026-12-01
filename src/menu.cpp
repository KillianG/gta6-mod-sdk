// The SDK's in-game menu. Mods add rows (victory_menu_api); the panel, the keys and the status
// line live here. Everything runs on the thread that renders the frame, with the mods' callbacks.
#include "host.h"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace menu {
namespace {

struct Item {
    void* owner = nullptr;
    std::string owner_name; // upper case, the panel's title while one mod owns every row
    std::string label;
    std::string description;
    victory_menu_item callbacks{};
};

struct Info {
    void* owner = nullptr;
    void(VICTORY_MOD_CALL* text)(void* user, char* out, size_t size) = nullptr;
    void* user = nullptr;
};

struct Notice {
    victory_menu_tone tone = VICTORY_MENU_INFO;
    std::string text;
    float left = 0.0f;
};

std::vector<Item> items;
std::vector<Info> infos;
std::vector<Notice> notices;
uint32_t generation = 0; // bumped whenever items or infos change

void* current_owner = nullptr;
std::string current_name;
bool several_owners = false;

bool open = false;
size_t selected = 0;
float panel_width_floor = 0.0f; // the panel only grows while it is open

std::string status = "Ready";
victory_menu_tone status_tone = VICTORY_MENU_INFO;
float status_age = 1.0f;

float repeat_timer = 0.0f;
int repeat_direction = 0;

constexpr float title_size = 30.0f;
constexpr float info_size = 19.0f;
constexpr float row_size = 24.0f;
constexpr float row_height = 38.0f;
constexpr float description_size = 17.0f;
constexpr float padding = 28.0f;
constexpr float notice_seconds = 6.0f;
const char* const hint = "Up/Down select   Left/Right change (Shift: large step)   Enter run   F5 close";

uint32_t tone_color(victory_menu_tone tone) {
    return tone == VICTORY_MENU_GOOD ? 0x86EFACFF : (tone == VICTORY_MENU_BAD ? 0xFCA5A5FF : 0xFDE68AFF);
}

void draw_text(const victory_mod_frame* frame, float x, float y, float size, uint32_t color, const char* text) {
    frame->draw_text(x + 2.0f, y + 2.0f, size, 0x000000D8, text);
    frame->draw_text(x, y, size, color, text);
}

float text_width(const victory_mod_frame* frame, float size, const char* text) {
    float width = 0.0f;
    float height = 0.0f;
    frame->measure_text(size, text, &width, &height);
    return width;
}

// Calls into a mod. A fault drops everything that mod added instead of being hit again.
enum class call { activate, adjust, value, describe, visible, info };

struct call_arguments {
    int direction = 0;
    int large = 0;
    int repeat = 0;
    char* out = nullptr;
    size_t size = 0;
    const char* text = nullptr; // result of describe
    int visible = 1;            // result of visible
    void(VICTORY_MOD_CALL* info)(void*, char*, size_t) = nullptr;
};

bool guarded_call(call kind, const victory_menu_item* callbacks, void* user, call_arguments* arguments) {
    __try {
        switch (kind) {
        case call::activate:
            callbacks->on_activate(user);
            break;
        case call::adjust:
            callbacks->on_adjust(user, arguments->direction, arguments->large, arguments->repeat);
            break;
        case call::value:
            callbacks->value(user, arguments->out, arguments->size);
            break;
        case call::describe:
            arguments->text = callbacks->describe(user);
            break;
        case call::visible:
            arguments->visible = callbacks->visible(user);
            break;
        case call::info:
            arguments->info(user, arguments->out, arguments->size);
            break;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* faulted_owner = nullptr;

bool call_mod(void* owner, call kind, const victory_menu_item* callbacks, void* user, call_arguments* arguments) {
    host::enter_mod(owner);
    const bool ok = guarded_call(kind, callbacks, user, arguments);
    host::leave_mod();
    if (!ok) {
        faulted_owner = owner;
    }
    return ok;
}

void recount_owners() {
    several_owners = std::ranges::any_of(items, [](const Item& item) { return item.owner != items.front().owner; });
}

// Left/Right with hold-to-repeat. Returns the direction; *repeat says whether it is a held key.
int horizontal_input(const victory_mod_frame* frame, bool* repeat) {
    *repeat = false;
    int direction = 0;
    if (frame->key_pressed(VK_LEFT)) {
        direction = -1;
    } else if (frame->key_pressed(VK_RIGHT)) {
        direction = 1;
    }
    if (direction != 0) {
        repeat_direction = direction;
        repeat_timer = 0.4f;
        return direction;
    }
    const int held = frame->key_down(VK_LEFT) ? -1 : (frame->key_down(VK_RIGHT) ? 1 : 0);
    if (held == 0 || held != repeat_direction) {
        repeat_direction = 0;
        return 0;
    }
    repeat_timer -= frame->delta_seconds;
    if (repeat_timer > 0.0f) {
        return 0;
    }
    repeat_timer = 0.06f;
    *repeat = true;
    return held;
}

void draw_notices(const victory_mod_frame* frame) {
    float y = 24.0f;
    for (auto& notice : notices) {
        notice.left -= frame->delta_seconds;
        draw_text(frame, 24.0f, y, 22.0f, notice.tone == VICTORY_MENU_GOOD ? 0x76E6A7FF : tone_color(notice.tone),
            notice.text.c_str());
        y += 30.0f;
    }
    std::erase_if(notices, [](const Notice& notice) { return notice.left <= 0.0f; });
}

struct Row {
    size_t item = 0;
    char value[96]{};
};

void draw_panel(const victory_mod_frame* frame, const std::vector<Row>& rows, const std::vector<std::string>& info_lines,
    const char* description) {
    const char* title = several_owners ? "MODS" : items.front().owner_name.c_str();
    float content_width = (std::max)({text_width(frame, title_size, title), text_width(frame, 16.0f, hint),
        text_width(frame, 18.0f, status.c_str()), text_width(frame, description_size, description), 420.0f});
    for (const auto& line : info_lines) {
        content_width = (std::max)(content_width, text_width(frame, info_size, line.c_str()));
    }
    for (const auto& row : rows) {
        const Item& item = items[row.item];
        // Every row's description, so the panel keeps its width while the selection moves.
        content_width = (std::max)({content_width, text_width(frame, description_size, item.description.c_str()),
            text_width(frame, row_size, item.label.c_str()) + text_width(frame, row_size, row.value) + 80.0f});
    }
    panel_width_floor = (std::max)(panel_width_floor, content_width);
    content_width = panel_width_floor;

    const float info_height = info_lines.empty() ? 0.0f : 26.0f * static_cast<float>(info_lines.size()) + 4.0f;
    const float panel_width = content_width + padding * 2.0f;
    const float panel_height =
        padding * 2.0f + 44.0f + info_height + row_height * static_cast<float>(rows.size()) + 98.0f;
    const float left = std::floor((static_cast<float>(frame->width) - panel_width) * 0.5f);
    const float top = std::floor((static_cast<float>(frame->height) - panel_height) * 0.5f);
    frame->draw_rect(left, top, panel_width, panel_height, 0x0B1220E6);
    frame->draw_rect(left, top, panel_width, 4.0f, 0x76E6A7FF);

    const float x = left + padding;
    float y = top + padding;
    draw_text(frame, x, y, title_size, 0x76E6A7FF, title);
    y += 44.0f;
    for (size_t i = 0; i < info_lines.size(); ++i) {
        draw_text(frame, x, y, info_size, i == 0 ? 0x93C5FDFF : 0xA7B0C0FF, info_lines[i].c_str());
        y += 26.0f;
    }
    if (!info_lines.empty()) {
        y += 4.0f;
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        const bool is_selected = i == selected;
        if (is_selected) {
            frame->draw_rect(left + 12.0f, y - 6.0f, panel_width - 24.0f, row_height - 4.0f, 0x334155E6);
        }
        const uint32_t color = is_selected ? 0xFDE68AFF : 0xE2E8F0FF;
        draw_text(frame, x, y, row_size, color, items[rows[i].item].label.c_str());
        if (rows[i].value[0]) {
            draw_text(frame, left + panel_width - padding - text_width(frame, row_size, rows[i].value), y, row_size, color,
                rows[i].value);
        }
        y += row_height;
    }
    y += 6.0f;
    draw_text(frame, x, y, description_size, 0xCBD5E1FF, description);
    y += 32.0f;
    // A flash, so every key press is visibly acknowledged.
    draw_text(frame, x, y, 18.0f, status_age < 0.25f ? 0xFFFFFFFF : tone_color(status_tone), status.c_str());
    y += 30.0f;
    draw_text(frame, x, y, 16.0f, 0x94A3B8FF, hint);
}

int VICTORY_MOD_CALL api_add_item(const victory_menu_item* item) {
    constexpr size_t required = offsetof(victory_menu_item, label) + sizeof(item->label);
    if (!item || item->struct_size < required || !item->label || !current_owner) {
        return 0;
    }
    Item added;
    added.owner = current_owner;
    added.label = item->label;
    // Only the part of the struct the mod knows about; later fields stay null.
    std::memcpy(&added.callbacks, item, (std::min)(static_cast<size_t>(item->struct_size), sizeof(added.callbacks)));
    added.description = added.callbacks.description ? added.callbacks.description : "";
    added.callbacks.label = nullptr; // the copies above are the ones used
    added.callbacks.description = nullptr;
    added.owner_name = current_name;
    std::ranges::transform(added.owner_name, added.owner_name.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    items.push_back(std::move(added));
    recount_owners();
    ++generation;
    return 1;
}

int VICTORY_MOD_CALL api_add_info(void(VICTORY_MOD_CALL* text)(void* user, char* out, size_t size), void* user) {
    if (!text || !current_owner) {
        return 0;
    }
    infos.push_back({current_owner, text, user});
    ++generation;
    return 1;
}

void VICTORY_MOD_CALL api_set_status(victory_menu_tone tone, const char* text) {
    status = text ? text : "";
    status_tone = tone;
    status_age = 0.0f;
    host::log(tone == VICTORY_MENU_BAD ? VICTORY_MOD_LOG_WARNING : VICTORY_MOD_LOG_INFO,
        ((current_name.empty() ? std::string("Menu") : current_name) + ": " + status).c_str());
}

void VICTORY_MOD_CALL api_notify(victory_menu_tone tone, const char* text) {
    notify(tone, text);
}

int VICTORY_MOD_CALL api_is_open() {
    return open ? 1 : 0;
}

const victory_menu_api menu_api = {
    sizeof(victory_menu_api),
    api_add_item,
    api_add_info,
    api_set_status,
    api_notify,
    api_is_open,
};

} // namespace

void set_current(void* owner, const char* name) {
    current_owner = owner;
    current_name = owner && name ? name : "";
}

void remove_owner(void* owner) {
    std::erase_if(items, [owner](const Item& item) { return item.owner == owner; });
    std::erase_if(infos, [owner](const Info& info) { return info.owner == owner; });
    if (items.empty()) {
        open = false;
    }
    recount_owners();
    selected = 0;
    ++generation;
}

void notify(victory_menu_tone tone, const char* text) {
    if (!text || !*text) {
        return;
    }
    if (notices.size() >= 6) {
        notices.erase(notices.begin());
    }
    notices.push_back({tone, text, notice_seconds});
}

void frame(const victory_mod_frame* frame) {
    status_age += frame->delta_seconds;
    draw_notices(frame);
    if (items.empty()) {
        return;
    }
    if (frame->key_pressed(VK_F5)) {
        open = !open;
        panel_width_floor = 0.0f;
    }
    if (!open) {
        draw_text(frame, 24.0f, static_cast<float>(frame->height) - 36.0f, 18.0f, 0xA7B0C0FF, "F5  Mod menu");
        return;
    }

    faulted_owner = nullptr;
    const uint32_t seen = generation;
    static std::vector<Row> rows;
    rows.clear();
    for (size_t i = 0; i < items.size(); ++i) {
        call_arguments arguments;
        if (items[i].callbacks.visible) {
            call_mod(items[i].owner, call::visible, &items[i].callbacks, items[i].callbacks.user, &arguments);
        }
        if (arguments.visible) {
            rows.push_back({i, {}});
        }
    }
    if (!rows.empty() && !faulted_owner) {
        selected = (std::min)(selected, rows.size() - 1);
        if (frame->key_pressed(VK_UP)) {
            selected = selected == 0 ? rows.size() - 1 : selected - 1;
        }
        if (frame->key_pressed(VK_DOWN)) {
            selected = (selected + 1) % rows.size();
        }
        // Copied: a callback may add rows, which moves the items.
        const victory_menu_item chosen = items[rows[selected].item].callbacks;
        void* const owner = items[rows[selected].item].owner;
        bool repeat = false;
        if (const int direction = horizontal_input(frame, &repeat); direction != 0 && chosen.on_adjust) {
            call_arguments arguments;
            arguments.direction = direction;
            arguments.large = frame->key_down(VK_SHIFT) ? 1 : 0;
            arguments.repeat = repeat ? 1 : 0;
            call_mod(owner, call::adjust, &chosen, chosen.user, &arguments);
        }
        if (frame->key_pressed(VK_RETURN) && chosen.on_activate && !faulted_owner) {
            call_mod(owner, call::activate, &chosen, chosen.user, nullptr);
        }
    }

    // Texts, asked after the keys so the frame shows what they changed.
    static std::vector<std::string> info_lines;
    info_lines.clear();
    const char* description = "";
    if (generation == seen && !faulted_owner) {
        for (const auto& info : infos) {
            char line[160] = "";
            call_arguments arguments;
            arguments.out = line;
            arguments.size = sizeof(line);
            arguments.info = info.text;
            if (call_mod(info.owner, call::info, nullptr, info.user, &arguments) && line[0]) {
                line[sizeof(line) - 1] = '\0';
                info_lines.emplace_back(line);
            }
        }
        for (size_t i = 0; i < rows.size(); ++i) {
            const Item& item = items[rows[i].item];
            if (item.callbacks.value) {
                call_arguments arguments;
                arguments.out = rows[i].value;
                arguments.size = sizeof(rows[i].value);
                call_mod(item.owner, call::value, &item.callbacks, item.callbacks.user, &arguments);
                rows[i].value[sizeof(rows[i].value) - 1] = '\0';
            }
            if (i == selected) {
                description = item.description.c_str();
                call_arguments arguments;
                if (item.callbacks.describe &&
                    call_mod(item.owner, call::describe, &item.callbacks, item.callbacks.user, &arguments) &&
                    arguments.text && *arguments.text) {
                    description = arguments.text;
                }
            }
        }
    }
    if (faulted_owner) {
        host::log(VICTORY_MOD_LOG_ERROR, "Menu: a mod's menu callback crashed; its rows were removed");
        remove_owner(faulted_owner);
        return;
    }
    if (generation != seen || rows.empty()) {
        return; // rows changed under us: draw the new set on the next frame
    }
    draw_panel(frame, rows, info_lines, description);
}

const victory_menu_api* api() {
    return &menu_api;
}

} // namespace menu
