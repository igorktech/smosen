#include "../src/tts.h"
#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_CAP 1024
#define TEXT_SIZE 21
#define LINE_HEIGHT 32
#define PADDING 20

enum {
    EDITOR,
    CLEAR,
    PITCH,
    SPEED,
    MOUTH,
    THROAT,
    PLAY,
    STOP,
    RESET,
    FOCUS_COUNT
};

static const Color Ink = {245, 238, 240, 255};
static const Color Muted = {184, 164, 172, 255};
static const Color Accent = {152, 27, 42, 255};
static const Color Surface = {18, 12, 17, 226};
static const Color Border = {83, 51, 64, 255};

typedef struct {
    char text[TEXT_CAP];
    int cursor, anchor, scroll;
    bool dragging;
    Vector2 positions[TEXT_CAP];
} Editor;

typedef struct {
    struct synth synth;
    Sound sound;
    bool initialized, loaded;
    double started, duration;
    float levels[120 * 60 + 1];
    int level_count;
    struct tts_controls controls;
} Audio;

static int minimum(int a, int b)
{
    return a < b ? a : b;
}

static int maximum(int a, int b)
{
    return a > b ? a : b;
}

static bool command_down(void)
{
    return IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) ||
           IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_RIGHT_SUPER);
}

static bool pressed(int key)
{
    return IsKeyPressed(key) || IsKeyPressedRepeat(key);
}

static const char *replace_selection(Editor *e, const char *input)
{
    char text[TEXT_CAP];
    int n = 0;
    for (; *input; input++) {
        unsigned char c = (unsigned char)*input;
        if (c == '\r')
            continue;
        if (c != '\n' && c != '\t' && (c < 32 || c > 126))
            return "Use English text with straight quotes and apostrophes.";
        if (n == TEXT_CAP - 1)
            return "Text is too long. Use fewer than 1024 characters.";
        text[n++] = c == '\t' ? ' ' : (char)c;
    }
    int lo = minimum(e->cursor, e->anchor), hi = maximum(e->cursor, e->anchor);
    int length = (int)strlen(e->text);
    if (length - (hi - lo) + n >= TEXT_CAP)
        return "Text is too long. Use fewer than 1024 characters.";
    memmove(e->text + lo + n, e->text + hi, (size_t)(length - hi + 1));
    memcpy(e->text + lo, text, (size_t)n);
    e->cursor = e->anchor = lo + n;
    return NULL;
}

static int layout_text(Editor *e, const float widths[128], float width)
{
    float x = 0, y = 0;
    int n = (int)strlen(e->text);
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)e->text[i];
        if (c != ' ' && c != '\n' && (i == 0 || e->text[i - 1] == ' ')) {
            float word = 0;
            for (int j = i;
                 e->text[j] && e->text[j] != ' ' && e->text[j] != '\n'; j++)
                word += widths[(unsigned char)e->text[j]];
            if (x && x + word > width && word <= width)
                x = 0, y += LINE_HEIGHT;
        }
        if (c != '\n' && x + widths[c] > width)
            x = 0, y += LINE_HEIGHT;
        e->positions[i] = (Vector2){x, y};
        if (c == '\n')
            x = 0, y += LINE_HEIGHT;
        else
            x += widths[c];
    }
    e->positions[n] = (Vector2){x, y};
    return (int)y / LINE_HEIGHT + 1;
}

static int hit_text(const Editor *e, float x, float y)
{
    float best = 1e30f;
    int found = 0;
    int length = (int)strlen(e->text);
    for (int i = 0; i <= length; i++) {
        float score =
            fabsf(e->positions[i].y - y) * 10000 + fabsf(e->positions[i].x - x);
        if (score < best)
            best = score, found = i;
    }
    return found;
}

static void move_cursor(Editor *e, int at, bool shift)
{
    e->cursor = maximum(0, minimum((int)strlen(e->text), at));
    if (!shift)
        e->anchor = e->cursor;
}

static void edit_keys(Editor *e, bool command, bool shift, const char **message)
{
    int n = (int)strlen(e->text);
    if (command && IsKeyPressed(KEY_A))
        e->anchor = 0, e->cursor = n;
    if (command && (IsKeyPressed(KEY_C) || IsKeyPressed(KEY_X))) {
        char copy[TEXT_CAP];
        int lo = minimum(e->cursor, e->anchor),
            size = abs(e->cursor - e->anchor);
        if (size) {
            memcpy(copy, e->text + lo, (size_t)size);
            copy[size] = 0;
            SetClipboardText(copy);
            if (IsKeyPressed(KEY_X))
                *message = replace_selection(e, "");
        }
    }
    if (command && IsKeyPressed(KEY_V)) {
        const char *paste = GetClipboardText();
        if (paste)
            *message = replace_selection(e, paste);
    }
    n = (int)strlen(e->text);
    if (pressed(KEY_LEFT))
        move_cursor(e,
                    !shift && e->cursor != e->anchor
                        ? minimum(e->cursor, e->anchor)
                        : e->cursor - 1,
                    shift);
    if (pressed(KEY_RIGHT))
        move_cursor(e,
                    !shift && e->cursor != e->anchor
                        ? maximum(e->cursor, e->anchor)
                        : e->cursor + 1,
                    shift);
    if (pressed(KEY_UP) || pressed(KEY_DOWN)) {
        Vector2 at = e->positions[e->cursor];
        move_cursor(
            e,
            hit_text(e, at.x,
                     at.y + (pressed(KEY_UP) ? -LINE_HEIGHT : LINE_HEIGHT)),
            shift);
    }
    if (pressed(KEY_HOME) || pressed(KEY_END)) {
        float y = e->positions[e->cursor].y;
        move_cursor(e,
                    command
                        ? (pressed(KEY_HOME) ? 0 : n)
                        : hit_text(e, pressed(KEY_HOME) ? -10000 : 10000, y),
                    shift);
    }
    if (pressed(KEY_BACKSPACE) || pressed(KEY_DELETE)) {
        if (e->cursor == e->anchor) {
            if (pressed(KEY_BACKSPACE) && e->cursor)
                e->anchor--;
            else if (pressed(KEY_DELETE) && e->cursor < n)
                e->anchor++;
        }
        *message = replace_selection(e, "");
    }
    if (!command && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)))
        *message = replace_selection(e, "\n");
}

static void label(Font font, const char *text, float x, float y, float size,
                  Color color)
{
    DrawTextEx(font, text, (Vector2){x, y}, size, 0, color);
}

static void panel(Rectangle box, Color fill, Color edge)
{
    float roundness = 28 / fminf(box.width, box.height);
    DrawRectangleRounded(box, roundness, 12, fill);
    DrawRectangleRoundedLinesEx(box, roundness, 12, 1, edge);
}

static bool button(Font font, Rectangle box, const char *text, int id,
                   int *focus, bool primary, bool enabled)
{
    bool hover = CheckCollisionPointRec(GetMousePosition(), box);
    if (hover && enabled)
        SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
    bool click = enabled && hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    if (click)
        *focus = id;
    Color fill = !enabled  ? Surface
                 : primary ? Accent
                 : hover   ? (Color){48, 25, 35, 245}
                           : Surface;
    if (hover && enabled && primary)
        fill = ColorBrightness(Accent, -.15f);
    panel(box, fill,
          *focus == id         ? Accent
          : primary && enabled ? fill
                               : Border);
    Vector2 size = MeasureTextEx(font, text, 18, 0);
    label(font, text, box.x + (box.width - size.x) / 2,
          box.y + (box.height - size.y) / 2, 18,
          !enabled  ? Muted
          : primary ? WHITE
                    : Ink);
    if (*focus == id)
        DrawRectangleRoundedLinesEx(
            (Rectangle){box.x - 3, box.y - 3, box.width + 6, box.height + 6},
            .55f, 12, 1, Accent);
    return click || (enabled && *focus == id && !command_down() &&
                     (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE)));
}

static void slider(Font font, Rectangle box, const char *name, const char *unit,
                   int id, int *focus, int *drag, int *value, int lo, int hi)
{
    Rectangle target = {box.x, box.y + 26, box.width, 44};
    bool hover = CheckCollisionPointRec(GetMousePosition(), target);
    if (hover) {
        SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            *focus = *drag = id;
    }
    if (*drag == id && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        float t = (GetMouseX() - box.x) / box.width;
        *value = maximum(lo, minimum(hi, (int)roundf(lo + t * (hi - lo))));
    }
    if (*focus == id) {
        int step =
            IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT) ? 10 : 1;
        if (pressed(KEY_LEFT))
            *value -= step;
        if (pressed(KEY_RIGHT))
            *value += step;
        if (IsKeyPressed(KEY_HOME))
            *value = lo;
        if (IsKeyPressed(KEY_END))
            *value = hi;
        *value = maximum(lo, minimum(hi, *value));
    }
    label(font, name, box.x, box.y, 17, Muted);
    const char *text = TextFormat("%d%s", *value, unit);
    float width = MeasureTextEx(font, text, 20, 0).x;
    label(font, text, box.x + box.width - width, box.y - 2, 20, Ink);
    float y = target.y + 22;
    float x = box.x + box.width * (*value - lo) / (hi - lo);
    DrawLineEx((Vector2){box.x, y}, (Vector2){box.x + box.width, y}, 4, Border);
    DrawLineEx((Vector2){box.x, y}, (Vector2){x, y}, 4, Accent);
    DrawCircleV((Vector2){x, y}, 8, Accent);
    if (*focus == id)
        DrawCircleLinesV((Vector2){x, y}, 12, Accent);
}

static void stop_audio(Audio *a)
{
    if (a->loaded)
        StopSound(a->sound);
    a->started = a->duration = 0;
}

static void prepare_voice(Audio *a, const struct tts_controls *controls)
{
    struct voice v;
    tts_voice_from_controls(&v, controls);
    if (!a->initialized || a->synth.v.pitch != v.pitch ||
        a->synth.v.speed != v.speed ||
        a->synth.v.formant_scale[0] != v.formant_scale[0] ||
        a->synth.v.formant_scale[1] != v.formant_scale[1]) {
        synth_init(&a->synth, &v);
        a->initialized = true;
    }
}

static const char *play_audio(Audio *a, const char *text,
                              const struct tts_controls *controls)
{
    stop_audio(a);
    prepare_voice(a, controls);
    int count = tts_measure(text, &a->synth.v);
    if (count <= 0)
        return count == 0
                   ? "Type some text to begin."
                   : "A word or sentence is too long. Try shorter sentences.";
    if (count > SYNTH_SAMPLE_RATE * 120)
        return "Use less text: playback is limited to two minutes.";
    int16_t *pcm = malloc((size_t)count * sizeof *pcm);
    if (!pcm)
        return "Not enough memory to prepare speech.";
    if (tts_render(&a->synth, text, pcm, count, NULL, NULL) != count) {
        free(pcm);
        return "Could not prepare speech. Try shorter sentences.";
    }
    a->level_count = (count * 60 + SYNTH_SAMPLE_RATE - 1) / SYNTH_SAMPLE_RATE;
    for (int f = 0; f < a->level_count; f++) {
        int begin = f * SYNTH_SAMPLE_RATE / 60;
        int end = minimum(count, (f + 1) * SYNTH_SAMPLE_RATE / 60);
        float sum = 0;
        for (int i = begin; i < end; i++) {
            float x = pcm[i] / 32768.0f;
            sum += x * x;
        }
        a->levels[f] = fminf(1, 4 * sqrtf(sum / (end - begin)));
    }
    if (a->loaded)
        UnloadSound(a->sound);
    a->sound = LoadSoundFromWave((Wave){.frameCount = (unsigned)count,
                                        .sampleRate = SYNTH_SAMPLE_RATE,
                                        .sampleSize = 16,
                                        .channels = 1,
                                        .data = pcm});
    free(pcm);
    a->loaded = IsSoundValid(a->sound);
    if (!a->loaded)
        return "Could not load audio for playback.";
    a->duration = (double)count / SYNTH_SAMPLE_RATE;
    a->started = GetTime();
    a->controls = *controls;
    PlaySound(a->sound);
    return NULL;
}

static bool same_controls(const struct tts_controls *a,
                          const struct tts_controls *b)
{
    return a->pitch == b->pitch && a->speed == b->speed &&
           a->mouth == b->mouth && a->throat == b->throat;
}

static const char *visual_shader =
    "#version 330\n"
    "in vec2 fragTexCoord; out vec4 finalColor; uniform vec2 motion;"
    "uniform int mark; uniform sampler2D texture0; uniform vec3 accent;\n"
    "void main() { vec2 p=fragTexCoord;"
    "if(mark==1) { vec3 c=texture(texture0,p).rgb;"
    "float ink=1.-min(c.r,min(c.g,c.b));"
    "vec3 color=c.r>c.g*1.5 ? accent : vec3(.96,.93,.94);"
    "finalColor=vec4(color,smoothstep(.08,.5,ink)); return; }"
    "float t=motion.x*.4, a=sqrt(clamp(motion.y,0.,1.));"
    "vec2 q=p*vec2(1.35,1.);"
    "q+=a*vec2(.24*sin(q.y*7.+t),.14*cos(q.x*6.-t));"
    "float folds=sin(q.x*5.+sin(q.y*6.+t)*1.4+t)"
    "+.7*cos(q.y*5.5-sin(q.x*4.-t));"
    "float field=.5+.5*sin(folds*2.8+q.y*4.+a*.8);"
    "float ribs=.3+.7*pow(.5+.5*sin(q.y*310.+folds*11.),3.);"
    "float glow=pow(field,4.)*ribs*(.65+a*.35);"
    "vec3 color=mix(vec3(.025,.012,.02),accent*1.3,glow);"
    "float grain=fract(sin(dot(p*vec2(1400.,1000.),"
    "vec2(12.9898,78.233)))*43758.5453)-.5;"
    "color+=grain*.024; finalColor=vec4(color,1.); }";

static Font load_font(void)
{
#if defined(__APPLE__)
    const char *path = "/System/Library/Fonts/Supplemental/Arial.ttf";
#elif defined(_WIN32)
    const char *path = "C:/Windows/Fonts/segoeui.ttf";
#else
    const char *path = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
#endif
    Font font =
        FileExists(path) ? LoadFontEx(path, 48, NULL, 0) : GetFontDefault();
    if (!font.texture.id)
        font = GetFontDefault();
    SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
    return font;
}

int main(void)
{
    static Audio audio;
    static Editor editor = {
        .text = "This is smosen, a small text to speech engine. "
                "It creates a voice using speech rules and formant synthesis. "
                "Four controls let you adjust pitch, speed, mouth, and throat. "
                "No neural models or internet connection are needed."};
    struct tts_controls controls;
    tts_default_controls(&controls);
    editor.cursor = editor.anchor = (int)strlen(editor.text);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI |
                   FLAG_MSAA_4X_HINT);
    InitWindow(940, 720, "smosen");
    SetWindowMinSize(820, 650);
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);
    InitAudioDevice();
    bool device = IsAudioDeviceReady();
    Font font = load_font();
    float widths[128] = {0};
    for (int c = 32; c < 127; c++) {
        char text[] = {(char)c, 0};
        widths[c] = MeasureTextEx(font, text, TEXT_SIZE, 0).x;
    }
    char logo_path[1024];
    snprintf(logo_path, sizeof logo_path, "%s../assets/logo.png",
             GetApplicationDirectory());
    Texture2D logo = {0};
    if (FileExists(logo_path))
        logo = LoadTexture(logo_path);
    if (logo.id)
        SetTextureFilter(logo, TEXTURE_FILTER_BILINEAR);
    Shader visual = LoadShaderFromMemory(NULL, visual_shader);
    int motion = GetShaderLocation(visual, "motion");
    int mark = GetShaderLocation(visual, "mark"), background = 0, wordmark = 1;
    float red[] = {Accent.r / 255.0f, Accent.g / 255.0f, Accent.b / 255.0f};
    SetShaderValue(visual, GetShaderLocation(visual, "accent"), red,
                   SHADER_UNIFORM_VEC3);
    float level = 0;
    double changed = 0;
    int focus = EDITOR, drag = -1;
    const char *message =
        device ? NULL : "Audio device unavailable. Check your sound settings.";
    while (!WindowShouldClose()) {
        struct tts_controls before = controls;
        int screen_width = GetScreenWidth(), height = GetScreenHeight();
        float width = fminf(screen_width - 80, 980),
              left = (screen_width - width) / 2;
        Rectangle box = {left, 176, width, height - 438};
        int rows = layout_text(&editor, widths, box.width - 2 * PADDING);
        int visible = (int)(box.height - 2 * PADDING) / LINE_HEIGHT;
        bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        bool command = command_down();
        if (IsKeyPressed(KEY_TAB))
            focus = (focus + (shift ? FOCUS_COUNT - 1 : 1)) % FOCUS_COUNT;
        SetMouseCursor(MOUSE_CURSOR_DEFAULT);
        if (CheckCollisionPointRec(GetMousePosition(), box)) {
            SetMouseCursor(MOUSE_CURSOR_IBEAM);
            editor.scroll -= (int)(GetMouseWheelMove() * 3);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                focus = EDITOR;
                editor.dragging = true;
                move_cursor(&editor,
                            hit_text(&editor, GetMouseX() - box.x - PADDING,
                                     GetMouseY() - box.y - PADDING +
                                         editor.scroll * LINE_HEIGHT),
                            shift);
            }
        }
        if (editor.dragging && IsMouseButtonDown(MOUSE_BUTTON_LEFT))
            editor.cursor = hit_text(&editor, GetMouseX() - box.x - PADDING,
                                     GetMouseY() - box.y - PADDING +
                                         editor.scroll * LINE_HEIGHT);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
            editor.dragging = false, drag = -1;
        int old_cursor = editor.cursor;
        if (focus == EDITOR)
            edit_keys(&editor, command, shift, &message);
        for (int c = GetCharPressed(); c; c = GetCharPressed()) {
            if (focus == EDITOR && !command && c >= 32) {
                if (c > 126)
                    message = "Use English text with straight quotes and "
                              "apostrophes.";
                else {
                    char text[] = {(char)c, 0};
                    message = replace_selection(&editor, text);
                }
            }
        }
        rows = layout_text(&editor, widths, box.width - 2 * PADDING);
        if (editor.cursor != old_cursor) {
            int line = (int)editor.positions[editor.cursor].y / LINE_HEIGHT;
            if (line < editor.scroll)
                editor.scroll = line;
            if (line >= editor.scroll + visible)
                editor.scroll = line - visible + 1;
        }
        editor.scroll =
            maximum(0, minimum(maximum(0, rows - visible), editor.scroll));
        bool playing = audio.loaded && IsSoundPlaying(audio.sound);
        double elapsed = audio.duration
                             ? fmin(audio.duration, GetTime() - audio.started)
                             : 0;
        int frame = (int)(elapsed * 60);
        float target =
            playing && frame < audio.level_count ? audio.levels[frame] : 0;
        level += (target - level) * fminf(1, GetFrameTime() * 15);
        BeginDrawing();
        ClearBackground((Color){9, 5, 8, 255});
        if (IsShaderValid(visual)) {
            float data[] = {(float)elapsed, level};
            SetShaderValue(visual, motion, data, SHADER_UNIFORM_VEC2);
            SetShaderValue(visual, mark, &background, SHADER_UNIFORM_INT);
            BeginShaderMode(visual);
            Texture2D texture = GetFontDefault().texture;
            DrawTexturePro(texture,
                           (Rectangle){0, 0, texture.width, texture.height},
                           (Rectangle){0, 0, screen_width, height},
                           (Vector2){0}, 0, WHITE);
            EndShaderMode();
        }
        if (logo.id && motion >= 0) {
            SetShaderValue(visual, mark, &wordmark, SHADER_UNIFORM_INT);
            BeginShaderMode(visual);
            DrawTexturePro(logo, (Rectangle){0, 0, logo.width, logo.height},
                           (Rectangle){left - 22, 10, 285, 95}, (Vector2){0}, 0,
                           WHITE);
            EndShaderMode();
        } else
            label(font, "smosen", left, 35, 40, Ink);
        label(font, "A voice, from text.",
              left + width -
                  MeasureTextEx(font, "A voice, from text.", 17, 0).x,
              54, 17, Muted);
        label(font, "Make it speak.", left, 127, 27, Ink);
        if (button(font, (Rectangle){left + width - 86, 119, 86, 42}, "Clear",
                   CLEAR, &focus, false, true)) {
            editor.text[0] = 0;
            editor.cursor = editor.anchor = editor.scroll = 0;
            message = NULL;
            focus = EDITOR;
        }
        panel(box, Surface, focus == EDITOR ? Accent : Border);
        BeginScissorMode((int)box.x + PADDING, (int)box.y + PADDING,
                         (int)box.width - 2 * PADDING,
                         (int)box.height - 2 * PADDING);
        if (!editor.text[0])
            label(font, "Type or paste English text here...", box.x + PADDING,
                  box.y + PADDING, TEXT_SIZE, Muted);
        int lo = minimum(editor.cursor, editor.anchor),
            hi = maximum(editor.cursor, editor.anchor);
        for (int i = 0; editor.text[i]; i++) {
            Vector2 at = editor.positions[i];
            at.x += box.x + PADDING;
            at.y += box.y + PADDING - editor.scroll * LINE_HEIGHT;
            if (at.y < box.y - LINE_HEIGHT || at.y > box.y + box.height)
                continue;
            unsigned char c = (unsigned char)editor.text[i];
            if (i >= lo && i < hi)
                DrawRectangleRec((Rectangle){at.x, at.y,
                                             c == '\n' ? 8 : widths[c],
                                             LINE_HEIGHT},
                                 Fade(Accent, .35f));
            if (c != '\n')
                DrawTextCodepoint(font, c, at, TEXT_SIZE, Ink);
        }
        if (focus == EDITOR && (int)(GetTime() * 2) % 2 == 0) {
            Vector2 at = editor.positions[editor.cursor];
            DrawRectangle(
                (int)(box.x + PADDING + at.x),
                (int)(box.y + PADDING + at.y - editor.scroll * LINE_HEIGHT), 1,
                TEXT_SIZE + 3, Accent);
        }
        EndScissorMode();
        if (rows > visible) {
            float track = box.height - 16, thumb = track * visible / rows;
            DrawRectangleRounded(
                (Rectangle){box.x + box.width - 8,
                            box.y + 8 +
                                (track - thumb) * editor.scroll /
                                    (rows - visible),
                            3, thumb},
                .8f, 4, Border);
        }
        float gap = 28, cell = (width - 2 * PADDING - gap * 3) / 4,
              control_y = box.y + box.height + 32;
        panel((Rectangle){left, control_y - 16, width, 98}, Surface, Border);
        slider(font, (Rectangle){left + PADDING, control_y, cell, 70}, "Pitch",
               " Hz", PITCH, &focus, &drag, &controls.pitch, 100, 300);
        slider(font,
               (Rectangle){left + PADDING + cell + gap, control_y, cell, 70},
               "Speed", "%", SPEED, &focus, &drag, &controls.speed, 75, 150);
        slider(
            font,
            (Rectangle){left + PADDING + (cell + gap) * 2, control_y, cell, 70},
            "Mouth", "%", MOUTH, &focus, &drag, &controls.mouth, 85, 115);
        slider(
            font,
            (Rectangle){left + PADDING + (cell + gap) * 3, control_y, cell, 70},
            "Throat", "%", THROAT, &focus, &drag, &controls.throat, 85, 115);
        float action_y = height - 100;
        DrawRectangleRounded((Rectangle){left, action_y - 22, width, 3}, .8f, 4,
                             Surface);
        if (audio.duration)
            DrawRectangleRounded(
                (Rectangle){left, action_y - 22,
                            (float)(width * elapsed / audio.duration), 3},
                .8f, 4, Accent);
        bool play = button(font, (Rectangle){left, action_y, 160, 48},
                           playing ? "Play again" : "Play", PLAY, &focus, true,
                           device && editor.text[0]);
        bool stop = button(font, (Rectangle){left + 174, action_y, 100, 48},
                           "Stop", STOP, &focus, false, playing);
        if (button(font, (Rectangle){left + width - 110, action_y, 110, 48},
                   "Reset voice", RESET, &focus, false, true))
            tts_default_controls(&controls);
        if (!same_controls(&before, &controls))
            changed = GetTime();
        bool update = playing && drag < 0 && GetTime() - changed > .12 &&
                      !same_controls(&controls, &audio.controls);
        if (device && (play || update ||
                       (command && (IsKeyPressed(KEY_ENTER) ||
                                    IsKeyPressed(KEY_KP_ENTER)))))
            message = play_audio(&audio, editor.text, &controls);
        if (stop || IsKeyPressed(KEY_ESCAPE))
            stop_audio(&audio);
        const char *status = message ? message : playing ? "Playing" : "Ready";
        label(font, status, left, height - 33, 14, message ? Accent : Muted);
        const char *hint = "Ctrl / Cmd + Enter to play   /   Esc to stop";
        if (!message)
            label(font, hint, left + width - MeasureTextEx(font, hint, 14, 0).x,
                  height - 33, 14, Muted);
        EndDrawing();
    }
    if (audio.loaded)
        UnloadSound(audio.sound);
    if (font.texture.id != GetFontDefault().texture.id)
        UnloadFont(font);
    if (logo.id)
        UnloadTexture(logo);
    if (IsShaderValid(visual))
        UnloadShader(visual);
    if (device)
        CloseAudioDevice();
    CloseWindow();
    return 0;
}
