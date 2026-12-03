#include <time.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(__linux__)
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>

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
// inherits our stdin and stderr, so it can still prompt on the terminal (e.g.
// for a password). Fails if the program cannot be started or exits non-zero.
char*
os_process_read(const char* program, const char* arg, int* file_length, void* (*allocator)(size_t))
{
	char* buffer;
	int failed;

#if defined(__linux__)
	int fds[2];
	if (pipe(fds) == -1)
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
		close(fds[0]);
		close(fds[1]);
		return NULL;
	}

	if (pid == 0)
	{
		dup2(fds[1], STDOUT_FILENO);
		close(fds[0]);
		close(fds[1]);
		// Executed directly, not through a shell, so the filename needs no quoting.
		execlp(program, program, arg, (char*)NULL);
		fprintf(stderr, "os_process_read: could not run %s\n", program);
		_exit(127);
	}

	close(fds[1]);
	FILE* stream = fdopen(fds[0], "rb");
	if (stream == NULL)
	{
		close(fds[0]);
		waitpid(pid, NULL, 0);
		return NULL;
	}

	buffer = os_stream_read(stream, program, file_length, allocator);
	fclose(stream);

	int status = 0;
	waitpid(pid, &status, 0);
	failed = !WIFEXITED(status) || WEXITSTATUS(status) != 0;
#else
	// Filenames cannot contain double quotes on Windows, so quoting is enough.
	size_t cmd_len = strlen(program) + strlen(arg) + 8;
	char* cmd = (char*)malloc(cmd_len);
	if (cmd == NULL)
		return NULL;
	snprintf(cmd, cmd_len, "%s \"%s\"", program, arg);

	fflush(stdout);
	FILE* stream = _popen(cmd, "rb");
	free(cmd);
	if (stream == NULL)
	{
		printf("os_process_read: could not run %s\n", program);
		return NULL;
	}

	buffer = os_stream_read(stream, program, file_length, allocator);
	failed = _pclose(stream) != 0;
#endif

	if (failed)
	{
		printf("os_process_read: %s %s failed\n", program, arg);
		free(buffer);
		return NULL;
	}

	return buffer;
}
