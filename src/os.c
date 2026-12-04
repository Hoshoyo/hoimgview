#include <time.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(__linux__)
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
#include <limits.h>
#include <fcntl.h>
#include <signal.h>
#include <termios.h>
#include <sys/mman.h>

void os_usleep(uint64_t microseconds)
{
	usleep(microseconds);
}

double os_time_us()
{
	struct timespec t_spec;
	clock_gettime(CLOCK_MONOTONIC_RAW, &t_spec);
	uint64_t res = t_spec.tv_nsec + 1000000000 * t_spec.tv_sec;
	return (double)res / 1000.0;
}

// Returns non-zero when stdin is a pipe or a redirected file, i.e. there is
// something to read that is not the terminal.
int os_stdin_is_redirected()
{
	struct stat st;
	if (fstat(STDIN_FILENO, &st) == -1)
		return 0;
	return S_ISFIFO(st.st_mode) || S_ISREG(st.st_mode);
}
#else
#include <windows.h>
#include <io.h>
#include <fcntl.h>
static double perf_frequency;
static void os_set_query_frequency() {
	LARGE_INTEGER li = { 0 };
	QueryPerformanceFrequency(&li);
	perf_frequency = (double)(li.QuadPart);
}
double os_time_us() {
	static initialized = 0;
	if (!initialized) {
		os_set_query_frequency();
		initialized = 1;
	}

	LARGE_INTEGER li = { 0 };
	QueryPerformanceCounter(&li);
	return ((double)(li.QuadPart) / perf_frequency) * 1000000.0;
}

PCHAR *CommandLineToArgvA(PCHAR CmdLine, int *_argc) {
  PCHAR *argv;
  PCHAR _argv;
  ULONG len;
  ULONG argc;
  CHAR a;
  ULONG i, j;

  BOOLEAN in_QM;
  BOOLEAN in_TEXT;
  BOOLEAN in_SPACE;

  len = strlen(CmdLine);
  i = ((len + 2) / 2) * sizeof(PVOID) + sizeof(PVOID);

  argv = (PCHAR *)LocalAlloc(LMEM_FIXED, i + (len + 2) * sizeof(CHAR));

  _argv = (PCHAR)(((PUCHAR)argv) + i);

  argc = 0;
  argv[argc] = _argv;
  in_QM = FALSE;
  in_TEXT = FALSE;
  in_SPACE = TRUE;
  i = 0;
  j = 0;

  while (a = CmdLine[i]) {
    if (in_QM) {
      if (a == '\"') {
        in_QM = FALSE;
      } else {
        _argv[j] = a;
        j++;
      }
    } else {
      switch (a) {
      case '\"':
        in_QM = TRUE;
        in_TEXT = TRUE;
        if (in_SPACE) {
          argv[argc] = _argv + j;
          argc++;
        }
        in_SPACE = FALSE;
        break;
      case ' ':
      case '\t':
      case '\n':
      case '\r':
        if (in_TEXT) {
          _argv[j] = '\0';
          j++;
        }
        in_TEXT = FALSE;
        in_SPACE = TRUE;
        break;
      default:
        in_TEXT = TRUE;
        if (in_SPACE) {
          argv[argc] = _argv + j;
          argc++;
        }
        _argv[j] = a;
        j++;
        in_SPACE = FALSE;
        break;
      }
    }
    i++;
  }
  _argv[j] = '\0';
  argv[argc] = NULL;

  (*_argc) = argc;
  return argv;
}

// Returns non-zero when stdin is a pipe or a redirected file, i.e. there is
// something to read that is not the terminal.
int os_stdin_is_redirected()
{
	HANDLE handle = GetStdHandle(STD_INPUT_HANDLE);
	if (handle == NULL || handle == INVALID_HANDLE_VALUE)
		return 0;
	DWORD type = GetFileType(handle);
	return (type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE);
}
#endif

int
ustring_unicode_to_utf8(unsigned int unicode, char* buffer)
{
  char* start = buffer;
  char* result = buffer;
  {
    if (unicode <= 0x7f)
    {
      *result++ = (unsigned char) unicode;
    }
    else if (unicode >= 0x80 && unicode <= 0x7ff)
    {
      unsigned char b1 = 0xc0 | (unicode >> 6);
      unsigned char b2 = 0x80 | ((unicode & 0x3f) | 0x30000000);
      *result++ = b1;
      *result++ = b2;
    }
    else if (unicode >= 0x800 && unicode <= 0xffff)
    {
      unsigned char b1 = 0xe0 | (unicode >> 12);
      unsigned char b2 = 0x80 | (((unicode >> 6) & 0x3f) | 0x30000000);
      unsigned char b3 = 0x80 | ((unicode & 0x3f) | 0x30000000);
      *result++ = b1;
      *result++ = b2;
      *result++ = b3;
    }
    else if (unicode >= 0x00010000 && unicode <= 0x001fffff)
    {
      unsigned char b1 = 0xf0 | (unicode >> 18);
      unsigned char b2 = 0x80 | (((unicode >> 12) & 0x3f) | 0x30000000);
      unsigned char b3 = 0x80 | (((unicode >> 6) & 0x3f) | 0x30000000);
      unsigned char b4 = 0x80 | ((unicode & 0x3f) | 0x30000000);
      *result++ = b1;
      *result++ = b2;
      *result++ = b3;
      *result++ = b4;
    }
  }
  return (int) (result - start);
}

char*
unicode_to_utf8(unsigned int* unicode, int length)
{
	char* mem = calloc(length * 4 + 1, sizeof(char));
    char* res = mem;
	for(int i = 0; i < length; ++i)
	{
		mem += ustring_unicode_to_utf8(unicode[i], mem);
	}
	return res;
}

char*
os_file_read(const char* path, int* file_length, void* (*allocator)(size_t))
{
	FILE* file;
	char* buffer;
	int len;

	file = fopen(path, "rb");
	if (file == NULL)
	{
		printf("os_file_read: could not open file %s", path);
		return NULL;
	}

	fseek(file, 0, SEEK_END);
	len = ftell(file);
	rewind(file);

	buffer = (char*)allocator((len + 1) * sizeof(char));
	if (fread(buffer, 1, len, file) != len)
	{
		printf("os_file_read: could not read file %s", path);
		fclose(file);
		free(buffer);
		return NULL;
	}

	fclose(file);

	buffer[len] = '\0';

	if (file_length)
		*file_length = len;

	return buffer;
}

// Reads the entirety of a stream into a single buffer. Since pipes cannot be
// seeked to know their length upfront, the buffer grows as needed.
static char*
os_stream_read(FILE* stream, const char* name, int* file_length, void* (*allocator)(size_t))
{
	size_t capacity = 1024 * 1024;
	size_t len = 0;
	char* buffer;

	buffer = (char*)allocator((capacity + 1) * sizeof(char));
	if (buffer == NULL)
		return NULL;

	for (;;)
	{
		len += fread(buffer + len, 1, capacity - len, stream);

		if (len < capacity)
			break; // end of file or read error

		char* grown = (char*)allocator((capacity * 2 + 1) * sizeof(char));
		if (grown == NULL)
		{
			printf("os_stream_read: out of memory reading %s\n", name);
			free(buffer);
			return NULL;
		}
		memcpy(grown, buffer, len);
		free(buffer);
		buffer = grown;
		capacity *= 2;
	}

	if (ferror(stream))
	{
		printf("os_stream_read: could not read %s\n", name);
		free(buffer);
		return NULL;
	}

	buffer[len] = '\0';

	if (file_length)
		*file_length = (int)len;

	return buffer;
}

// Reads the entirety of stdin into a single buffer.
char*
os_stdin_read(int* file_length, void* (*allocator)(size_t))
{
#if defined(_WIN32) || defined(_WIN64)
	// Without this stdin is translated (CRLF and ^Z as EOF), which corrupts
	// any binary data piped into it.
	_setmode(_fileno(stdin), _O_BINARY);
#endif
	return os_stream_read(stdin, "stdin", file_length, allocator);
}

// Runs `program arg` and returns everything it wrote to stdout. The child
// inherits our stderr. When stdin_data is given it is written to the child's
// stdin, which is then closed; otherwise the child inherits our stdin, so it
// can still prompt on the terminal (e.g. for a password). Fails if the program
// cannot be started or exits non-zero.
char*
os_process_read(const char* program, const char* arg, const char* stdin_data, int stdin_length,
	int* file_length, void* (*allocator)(size_t))
{
	char* buffer;
	int failed;

#if defined(__linux__)
	int out[2];
	int in[2] = { -1, -1 };
	if (pipe(out) == -1 || (stdin_data && pipe(in) == -1))
	{
		printf("os_process_read: could not create pipe\n");
		return NULL;
	}

	// Anything still buffered would otherwise be written twice, once by each process.
	fflush(stdout);
	fflush(stderr);

	pid_t pid = fork();
	if (pid == -1)
	{
		printf("os_process_read: could not fork\n");
		close(out[0]);
		close(out[1]);
		if (stdin_data) { close(in[0]); close(in[1]); }
		return NULL;
	}

	if (pid == 0)
	{
		dup2(out[1], STDOUT_FILENO);
		close(out[0]);
		close(out[1]);
		if (stdin_data)
		{
			dup2(in[0], STDIN_FILENO);
			close(in[0]);
			close(in[1]);
		}
		// Executed directly, not through a shell, so the filename needs no quoting.
		execlp(program, program, arg, (char*)NULL);
		fprintf(stderr, "os_process_read: could not run %s\n", program);
		_exit(127);
	}

	close(out[1]);
	if (stdin_data)
	{
		close(in[0]);
		// The child may exit without reading (e.g. file not found); that must
		// not kill us with SIGPIPE.
		signal(SIGPIPE, SIG_IGN);
		// Small enough to fit in the pipe buffer, so this does not block
		// while the child waits for us to read its output.
		const char* at = stdin_data;
		int left = stdin_length;
		while (left > 0)
		{
			ssize_t n = write(in[1], at, left);
			if (n <= 0) break;
			at += n;
			left -= (int)n;
		}
		close(in[1]);
	}

	FILE* stream = fdopen(out[0], "rb");
	if (stream == NULL)
	{
		close(out[0]);
		waitpid(pid, NULL, 0);
		return NULL;
	}

	buffer = os_stream_read(stream, program, file_length, allocator);
	fclose(stream);

	int status = 0;
	waitpid(pid, &status, 0);
	failed = !WIFEXITED(status) || WEXITSTATUS(status) != 0;
#else
	SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
	HANDLE out_r = NULL, out_w = NULL, in_r = NULL, in_w = NULL;

	if (!CreatePipe(&out_r, &out_w, &sa, 0))
	{
		printf("os_process_read: could not create pipe\n");
		return NULL;
	}
	SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);

	if (stdin_data)
	{
		if (!CreatePipe(&in_r, &in_w, &sa, 0))
		{
			printf("os_process_read: could not create pipe\n");
			CloseHandle(out_r);
			CloseHandle(out_w);
			return NULL;
		}
		SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
	}

	// Filenames cannot contain double quotes on Windows, so quoting is enough.
	size_t cmd_len = strlen(program) + strlen(arg) + 8;
	char* cmd = (char*)malloc(cmd_len);
	if (cmd == NULL)
		return NULL;
	snprintf(cmd, cmd_len, "\"%s\" \"%s\"", program, arg);

	STARTUPINFOA si = { 0 };
	PROCESS_INFORMATION pi = { 0 };
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdInput = stdin_data ? in_r : GetStdHandle(STD_INPUT_HANDLE);
	si.hStdOutput = out_w;
	si.hStdError = GetStdHandle(STD_ERROR_HANDLE);

	fflush(stdout);
	BOOL started = CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);
	free(cmd);
	CloseHandle(out_w);
	if (in_r) CloseHandle(in_r);
	if (!started)
	{
		printf("os_process_read: could not run %s\n", program);
		CloseHandle(out_r);
		if (in_w) CloseHandle(in_w);
		return NULL;
	}

	if (in_w)
	{
		DWORD written = 0;
		WriteFile(in_w, stdin_data, (DWORD)stdin_length, &written, NULL);
		CloseHandle(in_w);
	}

	int fd = _open_osfhandle((intptr_t)out_r, _O_RDONLY | _O_BINARY);
	FILE* stream = (fd != -1) ? _fdopen(fd, "rb") : NULL;
	if (stream)
	{
		buffer = os_stream_read(stream, program, file_length, allocator);
		fclose(stream); // also closes out_r
	}
	else
	{
		buffer = NULL;
		if (fd != -1) _close(fd); else CloseHandle(out_r);
	}

	DWORD code = 1;
	WaitForSingleObject(pi.hProcess, INFINITE);
	GetExitCodeProcess(pi.hProcess, &code);
	CloseHandle(pi.hProcess);
	CloseHandle(pi.hThread);
	failed = code != 0;
#endif

	if (failed)
	{
		printf("os_process_read: %s %s failed\n", program, arg);
		free(buffer);
		return NULL;
	}

	return buffer;
}

// Prompts on the terminal and reads a line without echoing it. Returns the
// length read (without the line ending), or -1 if there is no terminal.
int
os_read_password(const char* prompt, char* buffer, int size)
{
	int len = 0;
	if (size <= 0) return -1;

#if defined(__linux__)
	// The terminal itself, since stdin may be the image data piped in.
	int fd = open("/dev/tty", O_RDWR);
	if (fd == -1)
		return -1;

	write(fd, prompt, strlen(prompt));

	struct termios old_t, new_t;
	int have_t = tcgetattr(fd, &old_t) == 0;
	if (have_t)
	{
		new_t = old_t;
		new_t.c_lflag &= ~(ECHO);
		new_t.c_lflag |= ECHONL;
		tcsetattr(fd, TCSAFLUSH, &new_t);
	}

	char c;
	while (read(fd, &c, 1) == 1 && c != '\n' && c != '\r')
	{
		if (len < size - 1)
			buffer[len++] = c;
	}

	if (have_t)
		tcsetattr(fd, TCSAFLUSH, &old_t);
	else
		write(fd, "\n", 1);
	close(fd);
#else
	HANDLE in = CreateFileA("CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	HANDLE out = CreateFileA("CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (in == INVALID_HANDLE_VALUE)
	{
		if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
		return -1;
	}

	DWORD n = 0;
	if (out != INVALID_HANDLE_VALUE)
		WriteFile(out, prompt, (DWORD)strlen(prompt), &n, NULL);

	DWORD mode = 0;
	int have_mode = GetConsoleMode(in, &mode);
	if (have_mode)
		SetConsoleMode(in, (mode | ENABLE_LINE_INPUT) & ~ENABLE_ECHO_INPUT);

	char c;
	while (ReadFile(in, &c, 1, &n, NULL) && n == 1 && c != '\n' && c != '\r')
	{
		if (len < size - 1)
			buffer[len++] = c;
	}
	// Line input leaves the '\n' after a '\r'; drop it so it is not read later.
	if (c == '\r') ReadFile(in, &c, 1, &n, NULL);

	if (have_mode)
		SetConsoleMode(in, mode);
	if (out != INVALID_HANDLE_VALUE)
	{
		WriteFile(out, "\r\n", 2, &n, NULL);
		CloseHandle(out);
	}
	CloseHandle(in);
#endif

	buffer[len] = '\0';
	return len;
}

// Overwrites memory in a way the compiler will not optimize out.
void
os_secure_zero(void* memory, size_t size)
{
	volatile unsigned char* p = (volatile unsigned char*)memory;
	while (size--) *p++ = 0;
}

// Keeps memory out of swap, best effort.
void
os_secure_lock(void* memory, size_t size)
{
#if defined(__linux__)
	mlock(memory, size);
#else
	VirtualLock(memory, size);
#endif
}

static int
os_name_compare(const void* pa, const void* pb)
{
	const char* a = *(const char**)pa;
	const char* b = *(const char**)pb;
	size_t la = strlen(a), lb = strlen(b);
	int da = la > 0 && a[la - 1] == '/';
	int db = lb > 0 && b[lb - 1] == '/';
	if (da != db) return db - da; // directories first

	for (;; ++a, ++b)
	{
		int ca = (unsigned char)*a, cb = (unsigned char)*b;
		if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
		if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
		if (ca != cb || ca == 0) return ca - cb;
	}
}

static int
os_dir_list_push(char*** list, int* count, int* capacity, const char* name, int is_dir)
{
	if (*count == *capacity)
	{
		int cap = (*capacity == 0) ? 64 : *capacity * 2;
		char** grown = (char**)realloc(*list, cap * sizeof(char*));
		if (grown == NULL) return 0;
		*list = grown;
		*capacity = cap;
	}
	size_t len = strlen(name);
	char* entry = (char*)malloc(len + 2);
	if (entry == NULL) return 0;
	memcpy(entry, name, len);
	if (is_dir) entry[len++] = '/';
	entry[len] = '\0';
	(*list)[(*count)++] = entry;
	return 1;
}

// Joins a directory and a name with a single separator. Returns a malloc'd string.
char*
os_path_join(const char* dir, const char* name)
{
	size_t dl = strlen(dir), nl = strlen(name);
	int sep = dl > 0 && dir[dl - 1] != '/' && dir[dl - 1] != '\\';
	char* res = (char*)malloc(dl + sep + nl + 1);
	if (res == NULL) return NULL;
	memcpy(res, dir, dl);
	if (sep) res[dl] = '/';
	memcpy(res + dl + sep, name, nl + 1);
	return res;
}

void
os_dir_list_free(char** list, int count)
{
	for (int i = 0; i < count; ++i)
		free(list[i]);
	free(list);
}

#if defined(__linux__)
int
os_is_directory(const char* path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

// Returns the canonical absolute path, malloc'd, or NULL.
char*
os_path_absolute(const char* path)
{
	return realpath(path, NULL);
}

// Lists the entries of a directory, sorted, directories first and marked with
// a trailing '/'. Hidden entries are skipped; ".." is included unless at the root.
char**
os_dir_list(const char* path, int* out_count)
{
	DIR* dir = opendir(path);
	if (dir == NULL)
	{
		printf("os_dir_list: could not open directory %s\n", path);
		return NULL;
	}

	char** list = NULL;
	int count = 0, capacity = 0;
	int at_root = strcmp(path, "/") == 0;

	struct dirent* ent;
	while ((ent = readdir(dir)) != NULL)
	{
		const char* name = ent->d_name;
		if (name[0] == '.' && !(strcmp(name, "..") == 0 && !at_root))
			continue;

		int is_dir;
		if (ent->d_type != DT_UNKNOWN && ent->d_type != DT_LNK)
		{
			is_dir = ent->d_type == DT_DIR;
		}
		else
		{
			char* full = os_path_join(path, name);
			is_dir = full && os_is_directory(full);
			free(full);
		}

		if (!os_dir_list_push(&list, &count, &capacity, name, is_dir))
			break;
	}
	closedir(dir);

	qsort(list, count, sizeof(char*), os_name_compare);
	*out_count = count;
	return list;
}
#else
int
os_is_directory(const char* path)
{
	DWORD attr = GetFileAttributesA(path);
	return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

char*
os_path_absolute(const char* path)
{
	return _fullpath(NULL, path, 0);
}

char**
os_dir_list(const char* path, int* out_count)
{
	char* pattern = os_path_join(path, "*");
	if (pattern == NULL) return NULL;

	WIN32_FIND_DATAA data;
	HANDLE find = FindFirstFileA(pattern, &data);
	free(pattern);
	if (find == INVALID_HANDLE_VALUE)
	{
		printf("os_dir_list: could not open directory %s\n", path);
		return NULL;
	}

	char** list = NULL;
	int count = 0, capacity = 0;
	size_t pl = strlen(path);
	int at_root = (pl <= 3 && pl >= 2 && path[1] == ':');

	do
	{
		const char* name = data.cFileName;
		if (name[0] == '.' && !(strcmp(name, "..") == 0 && !at_root))
			continue;
		if (data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)
			continue;
		int is_dir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
		if (!os_dir_list_push(&list, &count, &capacity, name, is_dir))
			break;
	} while (FindNextFileA(find, &data));
	FindClose(find);

	qsort(list, count, sizeof(char*), os_name_compare);
	*out_count = count;
	return list;
}
#endif
