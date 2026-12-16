/* Headless GLES2 test on a DRM render node via EGL_MESA_platform_surfaceless.
 * Draws a red clear + a green triangle into an FBO, reads pixels back, checks them,
 * then times a fill-rate loop. Build: gcc -O2 gputest.c -o gputest -lEGL -lGLESv2 */
#define EGL_EGLEXT_PROTOTYPES
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static GLuint sh(GLenum type, const char *src)
{
	GLuint s = glCreateShader(type); GLint ok;
	glShaderSource(s, 1, &src, NULL); glCompileShader(s);
	glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok) { char log[512]; glGetShaderInfoLog(s, 512, NULL, log); printf("shader error: %s\n", log); exit(2); }
	return s;
}

int main(void)
{
	EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
	EGLint maj, min, n;
	if (!eglInitialize(d, &maj, &min)) { printf("eglInitialize failed 0x%x\n", eglGetError()); return 1; }
	EGLint ca[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
	EGLConfig cfg;
	printf("EGL %d.%d vendor=%s\n", maj, min, eglQueryString(d, EGL_VENDOR));
	if (!eglChooseConfig(d, ca, &cfg, 1, &n) || n < 1) { printf("no pbuffer config, using EGL_NO_CONFIG_KHR\n"); cfg = EGL_NO_CONFIG_KHR; }
	eglBindAPI(EGL_OPENGL_ES_API);
	EGLint cx[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, cx);
	if (!c || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c)) { printf("context failed 0x%x\n", eglGetError()); return 1; }
	printf("GL_VENDOR   %s\nGL_RENDERER %s\nGL_VERSION  %s\n", glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION));

	const int W = 512, H = 512;
	GLuint tex, fbo;
	glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { printf("fbo incomplete\n"); return 1; }

	GLuint p = glCreateProgram();
	glAttachShader(p, sh(GL_VERTEX_SHADER, "attribute vec2 pos; void main(){ gl_Position = vec4(pos,0.0,1.0); }"));
	glAttachShader(p, sh(GL_FRAGMENT_SHADER, "precision mediump float; uniform vec4 col; void main(){ gl_FragColor = col; }"));
	glBindAttribLocation(p, 0, "pos"); glLinkProgram(p); glUseProgram(p);
	GLint col = glGetUniformLocation(p, "col");
	static const float tri[] = { -1, -1, 1, -1, -1, 1 };	/* lower-left half */
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, tri); glEnableVertexAttribArray(0);

	glViewport(0, 0, W, H);
	glClearColor(1, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
	glUniform4f(col, 0, 1, 0, 1); glDrawArrays(GL_TRIANGLES, 0, 3);
	unsigned char px[4], px2[4];
	glReadPixels(20, 20, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);		/* inside triangle */
	glReadPixels(W - 20, H - 20, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px2);	/* outside */
	int ok = px[0] < 10 && px[1] > 245 && px2[0] > 245 && px2[1] < 10;
	printf("inside  = %d,%d,%d,%d (want green)\noutside = %d,%d,%d,%d (want red)\nRENDER %s\n",
	       px[0], px[1], px[2], px[3], px2[0], px2[1], px2[2], px2[3], ok ? "OK" : "WRONG");

	/* fill rate: 200 full-screen quads (2 triangles) */
	static const float quad[] = { -1, -1, 1, -1, -1, 1, 1, -1, 1, 1, -1, 1 };
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
	glFinish();
	double t0 = now();
	for (int i = 0; i < 200; i++) { glUniform4f(col, (i & 1), 0.5, 0.2, 1); glDrawArrays(GL_TRIANGLES, 0, 6); }
	glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
	double dt = now() - t0;
	printf("fill: 200 x %dx%d in %.3f s = %.0f Mpix/s\n", W, H, dt, 200.0 * W * H / dt / 1e6);
	return ok ? 0 : 3;
}
