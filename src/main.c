#include <stdio.h>
#define GRAPHICS_MATH_IMPLEMENT
#define HOGL_IMPLEMENT
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#include <ho_gl.h>
#include <gm.h>
#include <GLFW/glfw3.h>
#include "batcher.h"
#include <stdlib.h>
#include <string.h>
#include "font_load.h"
#include "font_render.h"
#include "input.h"
#include "os.h"

#define MIN(A, B) (((A) < (B)) ? (A) : (B))
#define MAX(A, B) (((A) > (B)) ? (A) : (B))

void set_tex_linear()
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
}
void set_tex_nearest()
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
}

static Font_Info font_info;

typedef struct {
    char* memory;   // owning allocation when data is not owned by stb_image
    char* data;
    char* filename;
    u32   texture;
    int   width;
    int   height;

    float x, y;
    float scale;

    bool  dragging;       // left button held, panning the image
    float drag_x, drag_y; // cursor position at the last dragged frame
} Image;

extern double scroll_y;
static Image g_image;

r64 os_time_us();

int image_destroy()
{
    if(g_image.memory)
        free(g_image.memory);      // raw image, data points inside this block
    else if(g_image.data)
        stbi_image_free(g_image.data);
    g_image.memory = 0;
    g_image.data = 0;
    g_image.filename = 0;
    // TODO(psv): free texture
    g_image.width = 0;
    g_image.height = 0;
    //glDeleteTextures(1, &g_image.texture);
    return 0;
}

// Takes ownership of data, which must have been allocated with malloc.
// Accepts any format stb_image understands, otherwise falls back to the raw
// layout [s32 width][s32 height][rgba pixels].
int image_load_from_memory(char* data, int length, char* name)
{
    if(!data || length <= 0) return -1;

    int x = 0, y = 0, comp = 0;
    stbi_set_flip_vertically_on_load(1);
    unsigned char* decoded = stbi_load_from_memory((unsigned char*)data, length, &x, &y, &comp, 4);

    if(decoded)
    {
        free(data);
        g_image.memory = 0;
        g_image.data = (char*)decoded;
        g_image.width = x;
        g_image.height = y;
    }
    else
    {
        char* at = data;
        if(length < (int)(2 * sizeof(int))) { free(data); return -1; }
        int width = *(int*)at;
        at += sizeof(int);
        int height = *(int*)at;
        at += sizeof(int);

        if(width <= 0 || height <= 0 ||
           (s64)width * (s64)height * 4 > (s64)length - (s64)(2 * sizeof(int)))
        {
            free(data);
            return -1;
        }

        g_image.memory = data;
        g_image.data = at;
        g_image.width = width;
        g_image.height = height;
    }

    g_image.filename = name;
    g_image.texture = batch_texture_create_from_data(g_image.data, g_image.width, g_image.height);
    g_image.scale = 1.0f;
    return 0;
}

static int has_extension(const char* filename, const char* ext)
{
    size_t flen = strlen(filename);
    size_t elen = strlen(ext);
    if(flen < elen) return 0;
    const char* a = filename + flen - elen;
    for(size_t i = 0; i < elen; ++i)
    {
        char c = a[i];
        if(c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if(c != ext[i]) return 0;
    }
    return 1;
}

// Unless --stateless is given, the cryptoview password is asked once and kept
// here, to be piped into cryptoview's stdin for every later .cryv file.
static bool g_stateless;
static char g_password[512]; // password followed by '\n', as cryptoview reads a line
static int  g_password_length; // including the '\n', 0 when none is kept

static void password_forget()
{
    os_secure_zero(g_password, sizeof(g_password));
    g_password_length = 0;
}

static char* cryv_read(char* filename, int* length)
{
    // Stateless: cryptoview prompts on the terminal itself, every time.
    if(g_stateless)
        return os_process_read("cryptoview", filename, 0, 0, length, malloc);

    if(g_password_length == 0)
    {
        int len = os_read_password("Enter password: ", g_password, sizeof(g_password) - 1);
        if(len < 0)
        {
            printf("Error: no terminal to read the cryptoview password from\n");
            password_forget();
            return 0;
        }
        g_password[len] = '\n';
        g_password_length = len + 1;
    }

    return os_process_read("cryptoview", filename, g_password, g_password_length, length, malloc);
}

int image_load(char* filename)
{
    int length = 0;
    char* data = 0;

    // Encrypted images are decrypted by cryptoview, which writes the plain
    // image bytes to its stdout.
    bool encrypted = has_extension(filename, ".cryv");
    if(encrypted)
        data = cryv_read(filename, &length);
    else
        data = os_file_read(filename, &length, malloc);

    if(!data) return -1;
    int res = image_load_from_memory(data, length, filename);

    // A wrong password does not make cryptoview fail, it just outputs garbage
    // that does not decode. Forget the password so the next attempt asks again.
    if(res != 0 && encrypted && g_password_length > 0)
    {
        printf("Error: could not decode %s, wrong password?\n", filename);
        password_forget();
    }
    return res;
}

int image_load_stdin()
{
    int length = 0;
    char* data = os_stdin_read(&length, malloc);
    if(!data) return -1;
    if(length == 0)
    {
        printf("Error: no image data on stdin\n");
        free(data);
        return -1;
    }
    return image_load_from_memory(data, length, "<stdin>");
}

// Directory browser: shown when a directory is opened instead of a file.
// Up/Down select, Enter opens the selection, Esc returns from an image to it.
typedef struct {
    bool   active;      // the list is showing instead of an image
    char*  path;        // absolute path of the listed directory, 0 when not browsing
    char** entries;     // names, directories end with '/'
    int    count;
    int    selected;
    int    scroll;      // first visible entry
    char   message[512];
} Dir_View;

static Dir_View g_dir;
static char* g_open_path; // owned path of the image being shown

// Takes ownership of path (malloc'd). Shows the image, keeping the directory
// listing around so Esc can return to it.
static int open_image_owned(char* path)
{
    image_destroy();
    if(image_load(path) != 0)
    {
        snprintf(g_dir.message, sizeof(g_dir.message), "Could not open %s", path);
        free(path);
        return -1;
    }
    free(g_open_path);
    g_open_path = path;
    g_image.filename = path;
    g_image.x = 0.0f;
    g_image.y = 0.0f;
    g_dir.active = false;
    g_dir.message[0] = 0;
    return 0;
}

// Lists a directory. When select_name is given, the entry with that name
// (without the trailing '/') starts selected.
static int dir_open(const char* path, const char* select_name)
{
    char* abs = os_path_absolute(path);
    if(!abs) return -1;

    int count = 0;
    char** entries = os_dir_list(abs, &count);
    if(!entries && count == 0)
    {
        // An empty directory also lists as no entries; only fail if it could not be opened.
        if(!os_is_directory(abs)) { free(abs); return -1; }
    }

    if(g_dir.entries) os_dir_list_free(g_dir.entries, g_dir.count);
    free(g_dir.path);
    g_dir.path = abs;
    g_dir.entries = entries;
    g_dir.count = count;
    // Start past "../" so Enter on a fresh listing opens something inside it.
    g_dir.selected = (count > 1 && strcmp(entries[0], "../") == 0) ? 1 : 0;
    g_dir.scroll = 0;
    g_dir.message[0] = 0;
    g_dir.active = true;

    if(select_name)
    {
        size_t len = strlen(select_name);
        for(int i = 0; i < count; ++i)
        {
            if(strncmp(entries[i], select_name, len) == 0 &&
               (entries[i][len] == 0 || (entries[i][len] == '/' && entries[i][len + 1] == 0)))
            {
                g_dir.selected = i;
                break;
            }
        }
    }

    image_destroy();
    return 0;
}

// Takes ownership of path (malloc'd): lists it if it is a directory,
// otherwise shows it as an image.
static int open_path_owned(char* path)
{
    if(os_is_directory(path))
    {
        int res = dir_open(path, 0);
        if(res != 0) snprintf(g_dir.message, sizeof(g_dir.message), "Could not open %s", path);
        free(path);
        return res;
    }
    return open_image_owned(path);
}

static void dir_activate_selected()
{
    if(g_dir.selected < 0 || g_dir.selected >= g_dir.count) return;
    char* name = g_dir.entries[g_dir.selected];

    if(strcmp(name, "../") == 0)
    {
        // Select the directory we came from in the parent's listing.
        char* current = g_dir.path;
        char* base = current + strlen(current);
        while(base > current && base[-1] != '/' && base[-1] != '\\') --base;
        char* child = strdup(base);
        char* parent = os_path_join(current, "..");
        if(parent && child) dir_open(parent, child);
        free(parent);
        free(child);
        return;
    }

    char* full = os_path_join(g_dir.path, name);
    if(!full) return;
    size_t len = strlen(full);
    if(len > 0 && full[len - 1] == '/')
    {
        full[len - 1] = 0;
        if(dir_open(full, 0) != 0)
            snprintf(g_dir.message, sizeof(g_dir.message), "Could not open %s", full);
        free(full);
        return;
    }
    open_image_owned(full);
}

static void dir_render(Hobatch_Context* ctx, int ww, int wh)
{
    float margin = 10.0f;
    float font_h = (float)font_info.font_size;
    float line_h = font_h + 6.0f;
    vec4 clip = (vec4){0, 0, 100000, 100000};

    // Header with the directory path.
    float y = wh - margin - line_h;
    batch_render_quad_color_solid(ctx, (vec3){0, y - 4.0f, 0}, ww, line_h + margin + 4.0f, (vec4){0.05f, 0.05f, 0.1f, 1});
    text_render(ctx, &font_info, g_dir.path, strlen(g_dir.path), 0,
        (vec2){margin, y + line_h * 0.3f}, clip, (vec4){0.7f, 0.7f, 0.7f, 1});
    y -= line_h + 4.0f;

    // Leave room at the bottom for the command line / message.
    float list_bottom = margin + line_h * 2.0f;
    int visible = (int)((y - list_bottom) / line_h) + 1;
    if(visible < 1) visible = 1;

    if(g_dir.selected < g_dir.scroll) g_dir.scroll = g_dir.selected;
    if(g_dir.selected >= g_dir.scroll + visible) g_dir.scroll = g_dir.selected - visible + 1;
    if(g_dir.scroll < 0) g_dir.scroll = 0;

    if(g_dir.count == 0)
    {
        char* empty = "(empty directory)";
        text_render(ctx, &font_info, empty, strlen(empty), 0,
            (vec2){margin, y + line_h * 0.3f}, clip, (vec4){0.6f, 0.6f, 0.6f, 1});
    }

    for(int i = g_dir.scroll; i < g_dir.count && i < g_dir.scroll + visible; ++i, y -= line_h)
    {
        char* name = g_dir.entries[i];
        size_t len = strlen(name);
        bool is_dir = len > 0 && name[len - 1] == '/';

        if(i == g_dir.selected)
            batch_render_quad_color_solid(ctx, (vec3){0, y, 0}, ww, line_h, (vec4){0.25f, 0.35f, 0.6f, 1});

        vec4 color = is_dir ? (vec4){0.6f, 0.8f, 1.0f, 1} : (vec4){1, 1, 1, 1};
        text_render(ctx, &font_info, name, len, 0,
            (vec2){margin, y + line_h * 0.3f}, clip, color);
    }

    if(g_dir.message[0])
    {
        text_render(ctx, &font_info, g_dir.message, strlen(g_dir.message), 0,
            (vec2){margin, margin + line_h}, clip, (vec4){1, 0.4f, 0.4f, 1});
    }
}

int init(int argc, char** argv)
{
    char* filename = 0;
    for(int i = 1; i < argc; ++i)
    {
        if(strcmp(argv[i], "--stateless") == 0 || strcmp(argv[i], "-s") == 0)
            g_stateless = true;
        else if(!filename)
            filename = argv[i];
    }

    if(!g_stateless)
        os_secure_lock(g_password, sizeof(g_password));

    // "-" as the filename reads the image from stdin, and so does having
    // nothing piped in on the command line but stdin redirected.
    if(filename && strcmp(filename, "-") != 0)
    {
        if(os_is_directory(filename))
            return dir_open(filename, 0);
        return image_load(filename);
    }

    if(filename || os_stdin_is_redirected())
        return image_load_stdin();

    return -1;
}

void command_handle()
{
    command.entered = false;
    command.running = false;

    command.buffer[command.length] = 0;
    char* str = unicode_to_utf8(command.buffer + 1, command.length - 1);
    open_path_owned(str);
    command.length = 0;
}

void render(Hobatch_Context* ctx, int ww, int wh)
{
    // Key events stay pending until read, so read these every frame: otherwise
    // a press from another mode would fire later, out of context.
    bool key_enter = input_key_handle_event(GLFW_KEY_ENTER) > 0;
    bool key_esc   = input_key_handle_event(GLFW_KEY_ESCAPE) > 0;
    bool key_up    = input_key_handle_event(GLFW_KEY_UP) > 0;
    bool key_down  = input_key_handle_event(GLFW_KEY_DOWN) > 0;
    bool key_pgup  = input_key_handle_event(GLFW_KEY_PAGE_UP) > 0;
    bool key_pgdn  = input_key_handle_event(GLFW_KEY_PAGE_DOWN) > 0;
    bool key_home  = input_key_handle_event(GLFW_KEY_HOME) > 0;
    bool key_end   = input_key_handle_event(GLFW_KEY_END) > 0;

    if(command.entered)
    {
        key_enter = false; // that Enter submitted the command
        command_handle();
    }

    if(key_esc && command.running)
    {
        // Cancel the command being typed.
        command.running = false;
        command.length = 0;
        key_esc = false;
    }

    if(g_dir.active)
    {
        if(!command.running)
        {
            double scroll = input_mouse_scroll_handle().y;
            int page = (int)((wh - 3.0f * font_info.font_size) / (font_info.font_size + 6.0f));
            if(page < 1) page = 1;

            if(key_up || scroll > 0.0)   g_dir.selected--;
            if(key_down || scroll < 0.0) g_dir.selected++;
            if(key_pgup) g_dir.selected -= page;
            if(key_pgdn) g_dir.selected += page;
            if(key_home) g_dir.selected = 0;
            if(key_end)  g_dir.selected = g_dir.count - 1;
            if(g_dir.selected >= g_dir.count) g_dir.selected = g_dir.count - 1;
            if(g_dir.selected < 0) g_dir.selected = 0;

            if(key_enter) dir_activate_selected();
        }

        if(g_dir.active)
        {
            dir_render(ctx, ww, wh);
            text_render_unicode(ctx, &font_info, command.buffer, command.length,
                0, (vec2){10, 10}, (vec4){0, 0, 100000, 100000}, (vec4){1,1,1,1});
            return;
        }
    }
    else if(key_esc && g_dir.path)
    {
        // Back to the directory the image was opened from.
        image_destroy();
        g_dir.active = true;
        dir_render(ctx, ww, wh);
        return;
    }

    // Pan the image by holding the left mouse button down. Tracked from the
    // absolute cursor position each frame rather than from the per-event
    // deltas, so motion is not lost when several move events land in one frame.
    {
        float mx = 0.0f, my = 0.0f;
        input_mouse_pos(&mx, &my);

        if(input_button_state(INPUT_MOUSE_LBUTTON) && !command.running)
        {
            if(g_image.dragging)
            {
                g_image.x += mx - g_image.drag_x;
                g_image.y -= my - g_image.drag_y; // screen y grows downwards, image y upwards
            }
            g_image.dragging = true;
            g_image.drag_x = mx;
            g_image.drag_y = my;
        }
        else
        {
            g_image.dragging = false;
        }
    }

    if(!command.running)
    {
        double scroll_y = input_mouse_scroll_handle().y;
        if(input_key_handle_event('L') > 0)
        {
            set_tex_linear();
        }
        if(input_key_handle_event('N') > 0)
        {
            set_tex_nearest();
        }
        if(input_key_handle_event('F') > 0)
        {
            g_image.x = 0;
            g_image.y = 0;
            float sw = (float)ww / (float)g_image.width;
            float sh = (float)wh / (float)g_image.height;
            g_image.scale = (sw < sh) ? sw : sh;
        }
        if(input_key_state('=') || scroll_y > 0.0f)
        {
            g_image.scale *= (1.01f - scroll_y * 0.1f);
        }
        
        if(input_key_state('-') || scroll_y < 0.0f)
        {
            g_image.scale *= (0.99f - scroll_y * 0.1f);
        }
        if(g_image.scale < 0.1f) g_image.scale = 0.1f;
        if(g_image.scale > 10.0f) g_image.scale = 10.0f;

        if(input_key_handle_event('R') > 0)
        {
            g_image.scale = 1.0f;
            g_image.x = 0.0f;
            g_image.y = 0.0f;
        }

        {
            if(input_key_state(GLFW_KEY_LEFT))
            {
                g_image.x -= (input_key_state_mod(GLFW_KEY_LEFT, INPUT_MOD_SHIFT)) ? 1.0f : 10.0f;
            }
            if(input_key_state(GLFW_KEY_RIGHT))
            {
                g_image.x += (input_key_state_mod(GLFW_KEY_RIGHT, INPUT_MOD_SHIFT)) ? 1.0f : 10.0f;
            }
            if(input_key_state(GLFW_KEY_UP))
            {
                g_image.y += (input_key_state_mod(GLFW_KEY_UP, INPUT_MOD_SHIFT)) ? 1.0f : 10.0f;
            }
            if(input_key_state(GLFW_KEY_DOWN))
            {
                g_image.y -= (input_key_state_mod(GLFW_KEY_DOWN, INPUT_MOD_SHIFT)) ? 1.0f : 10.0f;
            }
        }
    }

    int w = g_image.width;
    int h = g_image.height;
    float aspect_ratio = (float)w / (float)h;

    w = w * g_image.scale;
    h = h * g_image.scale;

    batch_render_quad_textured(ctx, 
        (vec3){g_image.x + ww / 2.0f - w / 2.0f, g_image.y + wh / 2.0f - h / 2.0f, 0.0},
        w, h, g_image.texture);
    text_render_unicode(ctx, &font_info, command.buffer, command.length, 
        0, (vec2){10, 10}, (vec4){0, 0, 100000, 100000}, (vec4){1,1,1,1});
}

#if defined(_WIN32) || defined(_WIN64)
INT WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
    PSTR lpCmdLine, INT nCmdShow)
{
    int argc = 0;
    PCHAR* argv = CommandLineToArgvA(GetCommandLineA(), &argc);
#else
int main(int argc, char** argv)
{
#endif
	if(glfwInit() == -1) {
        printf("Error: glfw could not initialize\n");
        return -1;
    }

    GLFWwindow* window = glfwCreateWindow(1024, 768, "HoImageView", 0, 0);
    if (!window)
    {
        printf("Error: glfw could not create window\n");
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if(hogl_init_gl_extensions() == -1) {
        printf("Error: ho_gl could not initialize extensions\n");
        return -1;
    }

    input_set_callbacks(window);
	
	glEnable(GL_DEPTH_TEST);
    glClearColor(0.1f, 0.1f, 0.2f, 1.0f);

    Hobatch_Context ctx = {0};
    batch_init(&ctx);

    Font_Load_Status fi = font_load_default(&font_info, 20);
    if(fi != FONT_LOAD_OK)
    {
        printf("Error loading font %d, none of the search paths could be loaded\n", fi);
        return 1;
    }

    glEnable(GL_CULL_FACE);
    glCullFace(GL_CCW);

    init(argc, argv);
    glfwSetWindowSize(window, MAX(g_image.width + 10.0f, 640), MAX(g_image.height + 10.0f, 480));

    int width = 0, height = 0;
	while(!glfwWindowShouldClose(window))
	{
        r64 start = os_time_us();
        glfwGetFramebufferSize(window, &width, &height);
        glViewport(0, 0, width, height);
        ctx.window_width = (r32)width;
        ctx.window_height = (r32)height;
        // Show this frame

        // Poll events for next frame
        glfwPollEvents();

        // clear next frame
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);

        render(&ctx, width, height);

        batch_flush(&ctx);
        //printf("Flush count: %d\n", ctx.flush_count);
        ctx.flush_count = 0;

#if defined(__linux__)
        double st = 16.0 * 1000.0 - (os_time_us() - start);
        if(st > 0.0) os_usleep(st);
#endif
        //printf("Frame took %f ms\n", (os_time_us() - start)/1000.0);

        glfwSwapBuffers(window);
	}
    password_forget();
	return 0;
}