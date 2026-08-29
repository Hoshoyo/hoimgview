#include <time.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(__linux__)
#include <unistd.h>
#include <sys/stat.h>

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

// Reads the entirety of stdin into a single buffer. Since stdin cannot be
// seeked to know its length upfront, the buffer grows as needed.
char*
os_stdin_read(int* file_length, void* (*allocator)(size_t))
{
	size_t capacity = 1024 * 1024;
	size_t len = 0;
	char* buffer;

#if defined(_WIN32) || defined(_WIN64)
	// Without this stdin is translated (CRLF and ^Z as EOF), which corrupts
	// any binary data piped into it.
	_setmode(_fileno(stdin), _O_BINARY);
#endif

	buffer = (char*)allocator((capacity + 1) * sizeof(char));
	if (buffer == NULL)
		return NULL;

	for (;;)
	{
		len += fread(buffer + len, 1, capacity - len, stdin);

		if (len < capacity)
			break; // end of file or read error

		char* grown = (char*)allocator((capacity * 2 + 1) * sizeof(char));
		if (grown == NULL)
		{
			printf("os_stdin_read: out of memory reading stdin");
			free(buffer);
			return NULL;
		}
		memcpy(grown, buffer, len);
		free(buffer);
		buffer = grown;
		capacity *= 2;
	}

	if (ferror(stdin))
	{
		printf("os_stdin_read: could not read stdin");
		free(buffer);
		return NULL;
	}

	buffer[len] = '\0';

	if (file_length)
		*file_length = (int)len;

	return buffer;
}
