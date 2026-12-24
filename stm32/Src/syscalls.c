/* The C library refers to these file functions even though nothing here uses files. */
#include <sys/stat.h>

int _close(int file)                         { (void)file; return -1; }
int _lseek(int file, int offset, int whence) { (void)file; (void)offset; (void)whence; return 0; }
int _read(int file, char *data, int length)  { (void)file; (void)data; (void)length; return 0; }
int _write(int file, char *data, int length) { (void)file; (void)data; return length; }
int _fstat(int file, struct stat *info)      { (void)file; info->st_mode = S_IFCHR; return 0; }
int _isatty(int file)                        { (void)file; return 1; }
