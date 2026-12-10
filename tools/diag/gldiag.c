/* Isolates the OpenGL start-up cost: creating a window and a WGL context,
 * against compiling and linking CUI's renderer shaders.
 *
 * docs/05 NFR-PERF-001 gives the cold start 150 ms for the first frame, and
 * docs/verification/m0-report.md records that a window created on CUI's
 * OpenGL path takes about 190 ms on the M0 machine while the software path
 * takes 10 ms. This program answers which half of the OpenGL path that is, so
 * the M0 report can say what M3 has to do about it.
 *
 *   yamd_gldiag
 *
 * Windows only; elsewhere it says so.
 */
#include <stdio.h>

#include "support/clock.h"

#if defined(_WIN32)
#  include <windows.h>
#  include <GL/gl.h>

typedef HGLRC(WINAPI *PFN_wglCreateContextAttribsARB)(HDC, HGLRC, const int *);
typedef const char *(WINAPI *PFN_glGetString)(GLenum);

static LRESULT CALLBACK diag_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CLOSE) return 0;
    return DefWindowProcW(h, m, w, l);
}

int main(void) {
    WNDCLASSEXW wc;
    HWND hwnd;
    HDC hdc;
    PIXELFORMATDESCRIPTOR pfd;
    double t0;
    HGLRC rc = NULL;
    LARGE_INTEGER freq, a, b;

    QueryPerformanceFrequency(&freq);
#define NOW(x) QueryPerformanceCounter(&(x))
#define MS(from, to) ((double)((to).QuadPart - (from).QuadPart) * 1e3 / (double)freq.QuadPart)

    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = diag_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"YaMDGlDiag";
    t0 = yamd_clock_system();
    if (!RegisterClassExW(&wc)) {
        printf("{\"error\":\"RegisterClassExW failed\"}\n");
        return 1;
    }
    NOW(a);
    hwnd = CreateWindowExW(0, L"YaMDGlDiag", L"diag", WS_OVERLAPPEDWINDOW, 0, 0, 800, 600,
                           NULL, NULL, wc.hInstance, NULL);
    NOW(b);
    printf("{\"create_window_ms\":%.2f", MS(a, b));
    if (!hwnd) {
        printf(",\"error\":\"CreateWindowExW failed\"}\n");
        return 1;
    }
    hdc = GetDC(hwnd);

    memset(&pfd, 0, sizeof pfd);
    pfd.nSize = sizeof pfd;
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;

    NOW(a);
    {
        int pf = ChoosePixelFormat(hdc, &pfd);
        SetPixelFormat(hdc, pf, &pfd);
    }
    NOW(b);
    printf(",\"choose_pixel_format_ms\":%.2f", MS(a, b));

    /* The legacy context first, which is how a GL 3.3 core context is reached. */
    NOW(a);
    {
        HGLRC legacy = wglCreateContext(hdc);
        if (legacy) {
            PFN_wglCreateContextAttribsARB create = (PFN_wglCreateContextAttribsARB)
                wglGetProcAddress("wglCreateContextAttribsARB");
            wglMakeCurrent(hdc, legacy);
            if (create) {
                static const int attribs[] = {
                    0x2091, 3,   /* WGL_CONTEXT_MAJOR_VERSION_ARB */
                    0x2092, 3,   /* WGL_CONTEXT_MINOR_VERSION_ARB */
                    0x9126, 0x1, /* WGL_CONTEXT_PROFILE_MASK_ARB, CORE */
                    0
                };
                rc = create(hdc, NULL, attribs);
                if (rc) wglMakeCurrent(hdc, rc);
            }
            if (!rc) rc = legacy;
        }
    }
    NOW(b);
    printf(",\"wgl_context_ms\":%.2f", MS(a, b));

    if (rc) {
        /* A single trivial shader pair, compiled and linked: the smallest part
         * of what CUI's renderer does at start-up. */
        PFN_glGetString get_string = (PFN_glGetString)wglGetProcAddress("glGetString");
        const char *version = get_string ? get_string(GL_VERSION) : NULL;
        printf(",\"gl_version\":\"%s\"", version ? version : "unknown");
        NOW(a);
        {
            typedef GLuint(WINAPI *PFN_glCreateShader)(GLenum);
            typedef void(WINAPI *PFN_glShaderSource)(GLuint, GLsizei, const char *const *, const GLint *);
            typedef void(WINAPI *PFN_glCompileShader)(GLuint);
            typedef GLuint(WINAPI *PFN_glCreateProgram)(void);
            typedef void(WINAPI *PFN_glAttachShader)(GLuint, GLuint);
            typedef void(WINAPI *PFN_glLinkProgram)(GLuint);
            PFN_glCreateShader create_shader = (PFN_glCreateShader)wglGetProcAddress("glCreateShader");
            PFN_glShaderSource shader_source = (PFN_glShaderSource)wglGetProcAddress("glShaderSource");
            PFN_glCompileShader compile_shader = (PFN_glCompileShader)wglGetProcAddress("glCompileShader");
            PFN_glCreateProgram create_program = (PFN_glCreateProgram)wglGetProcAddress("glCreateProgram");
            PFN_glAttachShader attach_shader = (PFN_glAttachShader)wglGetProcAddress("glAttachShader");
            PFN_glLinkProgram link_program = (PFN_glLinkProgram)wglGetProcAddress("glLinkProgram");
            if (create_shader && shader_source && compile_shader && create_program && attach_shader && link_program) {
                static const char *vs =
                    "#version 330 core\n"
                    "layout(location=0) in vec2 p; void main(){ gl_Position=vec4(p,0,1); }\n";
                static const char *fs =
                    "#version 330 core\n"
                    "out vec4 c; void main(){ c=vec4(1); }\n";
                GLuint v = create_shader(0x8B31), f = create_shader(0x8B30);
                GLuint prog;
                shader_source(v, 1, &vs, NULL);
                compile_shader(v);
                shader_source(f, 1, &fs, NULL);
                compile_shader(f);
                prog = create_program();
                attach_shader(prog, v);
                attach_shader(prog, f);
                link_program(prog);
            }
        }
        NOW(b);
        printf(",\"trivial_shader_ms\":%.2f", MS(a, b));
        wglMakeCurrent(NULL, NULL);
        if (rc) wglDeleteContext(rc);
    } else {
        printf(",\"wgl_context_ms_note\":\"no context\"");
    }
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);
    printf(",\"total_ms\":%.2f}\n", (yamd_clock_system() - t0) * 1e3);
    return 0;
}
#else
int main(void) {
    printf("{\"error\":\"the OpenGL diagnosis is written for Windows\"}\n");
    return 0;
}
#endif
