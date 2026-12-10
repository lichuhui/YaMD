/* A real window inside a test: a hidden window that runs the actual platform
 * loop, so a case can prove that what works in the headless context also works
 * through the window and its renderer (docs/06 §6.3.2 "真实窗口", last of the
 * borrowed facilities).
 *
 * The window is created hidden, so a case runs without showing anything and
 * without taking focus. It still goes through window creation, the platform's
 * input queue, the renderer and presentation — which is exactly the part the
 * headless context cannot cover.
 */
#ifndef YAMD_TESTS_FIXTURE_WINDOW_H
#define YAMD_TESTS_FIXTURE_WINDOW_H

#include <stddef.h>

#include <cui/cui_app.h>
#include <cui/cui.h>

/* True when this machine can create a window at all. A build server without a
 * display returns false, and the cases that need one report that instead of
 * failing. */
int yamd_fixture_window_available(void);

/* Opens a hidden window of the given size. Returns NULL when no window could
 * be made. */
cui_app *yamd_fixture_window_open(const char *title, int width, int height);

/* Runs `build` for `frames` frames through the real window loop and returns the
 * number of frames that actually ran. The window is destroyed afterwards. */
typedef void (*yamd_fixture_frame_fn)(cui_ctx *ui, void *user);
int yamd_fixture_window_run(const char *title, int width, int height, int frames,
                            yamd_fixture_frame_fn build, void *user);

/* Reads the last frame back as RGBA pixels, to prove the renderer produced
 * something. The buffer must be at least yamd_fixture_window_pixels() wide and
 * tall: CUI's frame buffer is in device pixels, which is the logical size times
 * the window's scale, so it is not 200 by 150 on a 125% display. Returns false
 * when the window cannot read its pixels back. */
int yamd_fixture_window_screenshot(cui_app *app, unsigned char *rgba, int width, int height);

/* The size of the window's frame buffer in pixels, or 0 when there is no
 * frame yet. */
void yamd_fixture_window_pixels(cui_app *app, int *width, int *height);

/* Advances an already open window by `frames` frames. A frame with nothing to
 * redraw waits for input, which a test never delivers, so each frame is asked
 * for explicitly with cui_request_redraw. Returns the frames that ran. */
int yamd_fixture_window_step(cui_app *app, int frames, yamd_fixture_frame_fn build, void *user);

/* The renderer the window ended up with: 1 for software, 0 otherwise. */
int yamd_fixture_window_is_software(cui_app *app);

#endif /* YAMD_TESTS_FIXTURE_WINDOW_H */
