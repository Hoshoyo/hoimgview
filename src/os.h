#pragma once

void os_usleep(uint64_t microseconds);
double os_time_us();
char* unicode_to_utf8(unsigned int* unicode, int length);
#if defined(_WIN32) || defined(_WIN64)
PCHAR* CommandLineToArgvA(PCHAR CmdLine, int *_argc);
#endif
char* os_file_read(const char* path, int* file_length, void* (*allocator)(size_t));
char* os_stdin_read(int* file_length, void* (*allocator)(size_t));
char* os_process_read(const char* program, const char* arg, int* file_length, void* (*allocator)(size_t));
int os_stdin_is_redirected();
