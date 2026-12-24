/*
 * test_nurbs_curves.exe: GLU draws NURBS curves as on Windows.
 *
 * SOLIDWORKS draws splines with gluNurbsCurve while they are edited or highlighted. In Wine without patch 0145 the
 * functions only stop with an assertion, and the view stays broken. The program draws curves in OpenGL's feedback
 * mode into a hidden window, and compares the number of lines, the length and the errors with those measured on
 * Windows 11. Exit 0 if all agree. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o test_nurbs_curves.exe test_nurbs_curves.c -lopengl32 -lglu32 -lgdi32 -luser32
 */
#include <math.h>
#include <stdio.h>
#include <windows.h>
#include <GL/gl.h>
#include <GL/glu.h>

#define VALUES 12   /* per vertex in GL_4D_COLOR_TEXTURE: x y z w, r g b a, s t r q */

static GLfloat buffer[60000];
static GLUnurbs *nurbs;
static GLenum errors[4];
static int error_count, failures;

static GLfloat bezier[4][3] = {{20, 20, 0}, {60, 180, 0}, {140, 20, 0}, {180, 180, 0}};
static GLfloat bezier_knots[8] = {0, 0, 0, 0, 1, 1, 1, 1};
static GLfloat spline[6][3] = {{20, 40, 0}, {40, 190, 0}, {80, 150, 0}, {120, 30, 0}, {170, 10, 0}, {190, 150, 0}};
static GLfloat spline_knots[10] = {0, 0, 0, 0, .3f, .65f, 1, 1, 1, 1};
static GLfloat arc[3][4] = {{180, 20, 0, 1}, {180 * .70710678f, 180 * .70710678f, 0, .70710678f}, {20, 180, 0, 1}};
static GLfloat arc_knots[6] = {0, 0, 0, 1, 1, 1};
static GLfloat texture[2] = {2, 7}, texture_knots[4] = {0, 0, 1, 1};
static GLfloat decreasing[8] = {0, 0, 0, 1, 0, 1, 1, 1}, uniform[8] = {0, 1, 2, 3, 4, 5, 6, 7};

static void CALLBACK on_error(GLenum error)
{
    if (error_count < 4) errors[error_count] = error;
    error_count++;
}

static void draw_bezier(void) { gluNurbsCurve(nurbs, 8, bezier_knots, 3, &bezier[0][0], 4, GL_MAP1_VERTEX_3); }
static void draw_spline(void) { gluNurbsCurve(nurbs, 10, spline_knots, 3, &spline[0][0], 4, GL_MAP1_VERTEX_3); }
static void draw_arc(void) { gluNurbsCurve(nurbs, 6, arc_knots, 4, &arc[0][0], 3, GL_MAP1_VERTEX_4); }
static void draw_texture(void) { gluNurbsCurve(nurbs, 4, texture_knots, 1, texture, 2, GL_MAP1_TEXTURE_COORD_1); }
static void draw_textured(void) { draw_texture(); draw_bezier(); }
static void draw_nothing(void) { }
static void draw_decreasing(void) { gluNurbsCurve(nurbs, 8, decreasing, 3, &bezier[0][0], 4, GL_MAP1_VERTEX_3); }
static void draw_uniform(void) { gluNurbsCurve(nurbs, 8, uniform, 3, &bezier[0][0], 4, GL_MAP1_VERTEX_3); }
static void draw_high_order(void) { gluNurbsCurve(nurbs, 8, bezier_knots, 3, &bezier[0][0], 9, GL_MAP1_VERTEX_3); }
static void draw_unknown(void) { gluNurbsCurve(nurbs, 8, bezier_knots, 3, &bezier[0][0], 4, 0x1234); }

static void check(const char *what, void (*draw)(void), int want_lines, float want_length, float want_texture,
                  GLenum want_error, GLenum want_error2)
{
    int count, i, lines = 0, ok, want_errors = !!want_error + !!want_error2;
    float length = 0, texture_end = 0;

    error_count = 0;
    errors[0] = errors[1] = 0;
    glFeedbackBuffer(ARRAYSIZE(buffer), GL_4D_COLOR_TEXTURE, buffer);
    glRenderMode(GL_FEEDBACK);
    gluBeginCurve(nurbs);
    draw();
    gluEndCurve(nurbs);
    count = glRenderMode(GL_RENDER);
    for (i = 0; i < count; i += 1 + 2 * VALUES)
    {
        const float *from = buffer + i + 1, *to = from + VALUES;

        if (buffer[i] != GL_LINE_TOKEN && buffer[i] != GL_LINE_RESET_TOKEN) break;
        lines++;
        length += hypotf(to[0] - from[0], to[1] - from[1]);
        if (to[8] > texture_end) texture_end = to[8];
    }
    ok = count >= 0 && i == count && lines == want_lines && fabsf(length - want_length) < .1f &&
         (!want_texture || fabsf(texture_end - want_texture) < .01f) &&
         error_count == want_errors && errors[0] == want_error && errors[1] == want_error2;
    if (!ok) failures++;
    printf("%s: %s: %d lines, length %.2f", ok ? "ok  " : "FAIL", what, lines, length);
    if (want_texture) printf(", texture up to %.2f", texture_end);
    printf(", errors %lu %lu", (unsigned long)errors[0], (unsigned long)errors[1]);
    if (!ok) printf(" (wanted %d, %.2f, %lu %lu)", want_lines, want_length, (unsigned long)want_error, (unsigned long)want_error2);
    printf("\n");
    fflush(stdout);
}

int main(void)
{
    PIXELFORMATDESCRIPTOR pfd = {0};
    HWND hwnd = CreateWindowA("static", "", WS_POPUP, 0, 0, 200, 200, 0, 0, 0, 0);
    HDC dc = GetDC(hwnd);

    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.cColorBits = 24;
    SetPixelFormat(dc, ChoosePixelFormat(dc, &pfd), &pfd);
    if (!wglMakeCurrent(dc, wglCreateContext(dc)))
    {
        printf("FAIL: no OpenGL context\n");
        return 1;
    }
    glViewport(0, 0, 200, 200);
    glMatrixMode(GL_PROJECTION);
    glOrtho(0, 200, 0, 200, -10, 10);
    glMatrixMode(GL_MODELVIEW);

    if (!(nurbs = gluNewNurbsRenderer()))
    {
        printf("FAIL: gluNewNurbsRenderer returned nothing\n");
        return 1;
    }
    gluNurbsCallback(nurbs, GLU_ERROR, (void (CALLBACK *)(void))on_error);

    check("Bezier curve, default accuracy", draw_bezier, 11, 251.45f, 0, 0, 0);
    gluNurbsProperty(nurbs, GLU_SAMPLING_TOLERANCE, 5);   /* as SOLIDWORKS does */
    check("Bezier curve", draw_bezier, 100, 252.1f, 0, 0, 0);
    check("spline", draw_spline, 203, 429.58f, 0, 0, 0);
    check("rational arc", draw_arc, 65, 251.32f, 0, 0, 0);
    check("curve with texture coordinate", draw_textured, 100, 252.1f, 7, 0, 0);
    check("nothing", draw_nothing, 0, 0, 0, GLU_NURBS_ERROR9, 0);
    check("only texture coordinates", draw_texture, 0, 0, 0, 0, 0);
    check("order too high", draw_high_order, 0, 0, 0, GLU_NURBS_ERROR2, GLU_NURBS_ERROR9);
    check("decreasing knots", draw_decreasing, 0, 0, 0, GLU_NURBS_ERROR3, GLU_NURBS_ERROR9);
    check("unknown type", draw_unknown, 0, 0, 0, GLU_NURBS_ERROR35, 0);
    gluNurbsProperty(nurbs, GLU_U_STEP, 10);              /* also limits the lines per strip */
    check("Bezier curve in short strips", draw_bezier, 62, 252.08f, 0, 0, 0);
    check("curve with uniform knots", draw_uniform, 22, 87.3f, 0, 0, 0);
    gluNurbsProperty(nurbs, GLU_SAMPLING_METHOD, GLU_DOMAIN_DISTANCE);
    check("spline with ten lines per unit", draw_spline, 12, 425.46f, 0, 0, 0);
    gluDeleteNurbsRenderer(nurbs);
    printf("%d failures\n", failures);
    return failures != 0;
}
