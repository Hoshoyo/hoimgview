#pragma once

void os_usleep(uint64_t microseconds);
double os_time_us();
char* unicode_to_utf8(unsigned int* unicode, int length);
#if defined(_WIN32) || defined(_WIN64)
PCHAR* CommandLineToArgvA(PCHAR CmdLine, int *_argc);
#endif
char* os_file_read(const char* path, int* file_length, void* (*allocator)(size_t));
char* os_stdin_read(int* file_length, void* (*allocator)(size_t));
char* os_process_read(const char* program, const char* arg, const char* stdin_data, int stdin_length,
	int* file_length, void* (*allocator)(size_t));
int os_read_password(const char* prompt, char* buffer, int size);
void os_secure_zero(void* memory, size_t size);
void os_secure_lock(void* memory, size_t size);
int os_stdin_is_redirected();
int os_is_directory(const char* path);
char* os_path_absolute(const char* path);
char* os_path_join(const char* dir, const char* name);
char** os_dir_list(const char* path, int* count);
void os_dir_list_free(char** list, int count);
