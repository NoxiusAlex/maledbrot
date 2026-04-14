#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <limits.h>
#include <string>
#include <unistd.h>

static bool file_exists(const char *path) { return access(path, F_OK) == 0; }

static std::string exe_dir() {
  // Получаем путь к текущему исполняемому файлу через /proc и берём его директорию.
  char buf[PATH_MAX] = {};
  ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (len <= 0) {
    return ".";
  }
  buf[len] = '\0';
  std::string p(buf);
  auto pos = p.find_last_of('/');
  if (pos == std::string::npos)
    return ".";
  return p.substr(0, pos);
}

int main(int argc, char **argv) {
  // Если пользователь явно не задал GPU-переменные,
  // пробуем автоматически выбрать дискретную карту.
  if (std::getenv("__NV_PRIME_RENDER_OFFLOAD") == nullptr &&
      std::getenv("DRI_PRIME") == nullptr) {
    if (file_exists("/proc/driver/nvidia/version")) {
      setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 1);
      setenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia", 1);
    } else if (file_exists("/sys/class/drm/card1/device")) {
      setenv("DRI_PRIME", "1", 1);
    }
  }

  std::string bin = exe_dir() + "/app.bin";
  if (!file_exists(bin.c_str())) {
    std::fprintf(stderr, "app.bin not found: %s\n", bin.c_str());
    return 1;
  }

  // Собираем argv для app.bin и передаём все аргументы как есть.
  std::string arg0 = bin;
  char **new_argv = new char *[argc + 1];
  new_argv[0] = const_cast<char *>(arg0.c_str());
  for (int i = 1; i < argc; ++i)
    new_argv[i] = argv[i];
  new_argv[argc] = nullptr;

  // Заменяем текущий процесс на app.bin (успех = возврата нет).
  execv(new_argv[0], new_argv);
  std::fprintf(stderr, "execv failed: %s\n", std::strerror(errno));
  return 1;
}
