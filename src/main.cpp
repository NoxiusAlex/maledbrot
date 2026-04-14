#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glad/gl.h>

#include <cmath>
#include <iostream>
#include <stdexcept>

// Эти символы генерируются в generated/*.cpp (см. embed_spirv.cmake)
extern "C" {
extern const unsigned char fullscreen_vert_spv[];
extern const unsigned int fullscreen_vert_spv_size;

extern const unsigned char pixel_frag_spv[];
extern const unsigned int pixel_frag_spv_size;
}

static void framebuffer_size_callback(GLFWwindow *, int w, int h) {
  glViewport(0, 0, w, h);
}

static double g_scrollDelta = 0.0;
static bool g_mouseDown = false;
static double g_lastX = 0.0;
static double g_lastY = 0.0;
// Параметры "камеры" во фрактале (центр области + масштаб).
static double g_centerX = -0.74364388703;
static double g_centerY = 0.13182590421;
static double g_zoom = 1.0;
// Количество итераций для алгоритма Мандельброта в шейдере.
static int g_maxIter = 100;
// Offscreen-буфер: сначала рисуем в него, затем копируем в окно.
static GLuint g_fbo = 0;
static GLuint g_fboTex = 0;
static int g_fboW = 0;
static int g_fboH = 0;

static void scroll_callback(GLFWwindow *, double, double yoffset) {
  g_scrollDelta += yoffset;
}

static void mouse_button_callback(GLFWwindow *window, int button, int action,
                                  int) {
  if (button != GLFW_MOUSE_BUTTON_LEFT)
    return;
  if (action == GLFW_PRESS) {
    g_mouseDown = true;
    glfwGetCursorPos(window, &g_lastX, &g_lastY);
  } else if (action == GLFW_RELEASE) {
    g_mouseDown = false;
  }
}

static void cursor_pos_callback(GLFWwindow *window, double x, double y) {
  if (!g_mouseDown)
    return;
  double dx = x - g_lastX;
  double dy = y - g_lastY;
  g_lastX = x;
  g_lastY = y;

  int w, h;
  glfwGetFramebufferSize(window, &w, &h);
  if (h <= 0)
    return;
  // Перевод пиксельного сдвига мыши в сдвиг по координатам фрактала.
  const double scale = g_zoom / (double)h;
  g_centerX -= (double)dx * scale;
  g_centerY += (double)dy * scale;
}

static void ensure_render_target(int w, int h) {
  if (w <= 0 || h <= 0)
    return;
  if (w == g_fboW && h == g_fboH)
    return;
  // Пересоздаём FBO-текстуру при смене размера рендера.
  g_fboW = w;
  g_fboH = h;

  if (g_fboTex == 0)
    glGenTextures(1, &g_fboTex);
  glBindTexture(GL_TEXTURE_2D, g_fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, g_fboW, g_fboH, 0, GL_RGBA,
               GL_UNSIGNED_BYTE, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

  if (g_fbo == 0)
    glGenFramebuffers(1, &g_fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                         g_fboTex, 0);
  GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (status != GL_FRAMEBUFFER_COMPLETE) {
    std::cerr << "FBO incomplete: " << status << "\n";
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static void printProgramLog(GLuint program) {
  GLint ok = 0;
  glGetProgramiv(program, GL_LINK_STATUS, &ok);
  if (ok)
    return;

  GLint len = 0;
  glGetProgramiv(program, GL_INFO_LOG_LENGTH, &len);
  std::string log(len, '\0');
  glGetProgramInfoLog(program, len, nullptr, log.data());
  std::cerr << "[Program link error]\n" << log << "\n";
}

static void printShaderLog(GLuint shader, const char *label) {
  GLint ok = 0;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (ok)
    return;

  GLint len = 0;
  glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &len);
  std::string log(len, '\0');
  glGetShaderInfoLog(shader, len, nullptr, log.data());
  std::cerr << "[Shader error] " << label << "\n" << log << "\n";
}

static GLuint createShaderFromEmbeddedSpv(GLenum stage,
                                          const unsigned char *bytes,
                                          unsigned int byteCount,
                                          const char *label,
                                          const char *entryPoint = "main") {
  GLuint sh = glCreateShader(stage);

  // Загружаем SPIR-V бинарник в shader object
  glShaderBinary(1, &sh, GL_SHADER_BINARY_FORMAT_SPIR_V, bytes,
                 (GLsizei)byteCount);

  // "Специализация" (по сути финальная стадия компиляции)
  glSpecializeShader(sh, entryPoint, 0, nullptr, nullptr);

  printShaderLog(sh, label);

  GLint ok = 0;
  glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    glDeleteShader(sh);
    throw std::runtime_error(std::string("SPIR-V specialize failed: ") + label);
  }
  return sh;
}

static GLuint createProgramFromEmbeddedSpv() {
  if (!GLAD_GL_ARB_gl_spirv) {
    throw std::runtime_error(
        "GL_ARB_gl_spirv is NOT supported by your OpenGL driver/context.");
  }

  GLuint vs = createShaderFromEmbeddedSpv(GL_VERTEX_SHADER, fullscreen_vert_spv,
                                          fullscreen_vert_spv_size,
                                          "fullscreen.vert.spv");

  GLuint fs =
      createShaderFromEmbeddedSpv(GL_FRAGMENT_SHADER, pixel_frag_spv,
                                  pixel_frag_spv_size, "pixel.frag.spv");

  GLuint prog = glCreateProgram();
  glAttachShader(prog, vs);
  glAttachShader(prog, fs);
  glLinkProgram(prog);

  glDeleteShader(vs);
  glDeleteShader(fs);

  printProgramLog(prog);

  GLint ok = 0;
  glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  if (!ok) {
    glDeleteProgram(prog);
    throw std::runtime_error("Program link failed.");
  }
  return prog;
}

int main() {
  if (!glfwInit()) {
    std::cerr << "Failed to init GLFW\n";
    return 1;
  }

  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

  GLFWwindow *window =
      glfwCreateWindow(800, 600, "SPIR-V embedded shader", nullptr, nullptr);
  if (!window) {
    std::cerr << "Failed to create window\n";
    glfwTerminate();
    return 1;
  }
  glfwMakeContextCurrent(window);
  glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
  glfwSetScrollCallback(window, scroll_callback);
  glfwSetMouseButtonCallback(window, mouse_button_callback);
  glfwSetCursorPosCallback(window, cursor_pos_callback);

  if (!gladLoadGL((GLADloadfunc)glfwGetProcAddress)) {
    std::cerr << "Failed to init GLAD\n";
    return 1;
  }

  GLuint program = 0;
  try {
    // Вершинный и фрагментный шейдеры уже встроены в бинарник как SPIR-V.
    program = createProgramFromEmbeddedSpv();
  } catch (const std::exception &e) {
    std::cerr << e.what() << "\n";
    glfwTerminate();
    return 1;
  }

  // Fullscreen quad (2 треугольника) - рендерим весь экран одним draw call.
  float vertices[] = {-1.f, -1.f, 1.f, -1.f, 1.f, 1.f, -1.f, 1.f};
  unsigned int indices[] = {0, 1, 2, 2, 3, 0};

  GLuint VAO, VBO, EBO;
  glGenVertexArrays(1, &VAO);
  glGenBuffers(1, &VBO);
  glGenBuffers(1, &EBO);

  glBindVertexArray(VAO);
  glBindBuffer(GL_ARRAY_BUFFER, VBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices,
               GL_STATIC_DRAW);

  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void *)0);
  glEnableVertexAttribArray(0);

  constexpr GLint LOC_RES = 0;
  constexpr GLint LOC_TIME = 1;
  constexpr GLint LOC_CENTER = 2;
  constexpr GLint LOC_ZOOM = 3;
  constexpr GLint LOC_MAXITER = 4;
  // Таймеры для FPS и "быстрого режима" во время взаимодействия.
  double lastTime = glfwGetTime();
  double fpsTime = lastTime;
  int fpsFrames = 0;
  double lastInteraction = lastTime;
  while (!glfwWindowShouldClose(window)) {
    int w, h;
    glfwGetFramebufferSize(window, &w, &h);
    double now = glfwGetTime();
    double dt = now - lastTime;
    lastTime = now;

    fpsFrames++;
    if (now - fpsTime >= 1.0) {
      double fps = fpsFrames / (now - fpsTime);
      std::cout << "FPS: " << fps << "\n";
      fpsTime = now;
      fpsFrames = 0;
    }

    bool anyInput = false;
    // WASD: панорама по плоскости комплексных координат.
    const double panSpeed = 0.8 * g_zoom;
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
      g_centerY += panSpeed * (double)dt, anyInput = true;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
      g_centerY -= panSpeed * (double)dt, anyInput = true;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
      g_centerX -= panSpeed * (double)dt, anyInput = true;
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
      g_centerX += panSpeed * (double)dt, anyInput = true;

    const double zoomSpeed = 1.6;
    // Q/E + колесо: изменение масштаба.
    if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS)
      g_zoom *= std::exp(-zoomSpeed * (double)dt), anyInput = true;
    if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS)
      g_zoom *= std::exp(zoomSpeed * (double)dt), anyInput = true;

    if (g_scrollDelta != 0.0) {
      g_zoom *= std::pow(0.9, (double)g_scrollDelta);
      g_scrollDelta = 0.0;
      anyInput = true;
    }
    // if (g_zoom < 1e-12)
    //   g_zoom = 1e-12;

    const int iterStep = 2;
    // Shift/Ctrl: меняем качество/стоимость рендера (число итераций).
    if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
        glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS)
      g_maxIter += iterStep, anyInput = true;
    if (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS ||
        glfwGetKey(window, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS)
      g_maxIter -= iterStep, anyInput = true;
    if (g_maxIter < 10)
      g_maxIter = 10;
    if (g_maxIter > 4000)
      g_maxIter = 4000;

    if (g_mouseDown)
      anyInput = true;
    if (anyInput)
      lastInteraction = now;

    bool fastMode = (now - lastInteraction) < 0.25;
    // Пока пользователь двигает сцену, рендерим в 1/2 разрешения для FPS.
    double renderScale = fastMode ? 0.5 : 1.0;
    int rw = (int)std::floor(w * renderScale);
    int rh = (int)std::floor(h * renderScale);
    if (rw < 1)
      rw = 1;
    if (rh < 1)
      rh = 1;
    ensure_render_target(rw, rh);
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
    glViewport(0, 0, rw, rh);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(program);

    // Передаём параметры фрактала в шейдер (uniform locations 0..4).
    glUniform2d(LOC_RES, (double)rw, (double)rh);
    glUniform1d(LOC_TIME, glfwGetTime());
    glUniform2d(LOC_CENTER, g_centerX, g_centerY);
    glUniform1d(LOC_ZOOM, g_zoom);
    glUniform1i(LOC_MAXITER, g_maxIter);
    glBindVertexArray(VAO);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    // Апскейл из offscreen-буфера в размер окна.
    glBlitFramebuffer(0, 0, rw, rh, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);

    glfwSwapBuffers(window);
    glfwPollEvents();
  }

  glDeleteProgram(program);
  if (g_fboTex)
    glDeleteTextures(1, &g_fboTex);
  if (g_fbo)
    glDeleteFramebuffers(1, &g_fbo);
  glfwTerminate();
  return 0;
}
