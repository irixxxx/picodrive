/*
 * PicoDrive
 * (C) notaz, 2009,2010
 *
 * This work is licensed under the terms of MAME license.
 * See COPYING file in the top-level directory.
 */
#include <windows.h>
#include <stdio.h>
#include <dirent.h>

#include "../libpicofe/plat.h"
#include "../libpicofe/posix.h"
#include "../common/emu.h"
#include <pico/pico_int.h>

int plat_is_dir(const char *path)
{
	DWORD attr = GetFileAttributes(path);
	return (attr != INVALID_FILE_ATTRIBUTES &&
		(attr & FILE_ATTRIBUTE_DIRECTORY)) ? 1 : 0;
}

static int perf_counter_us(ULONGLONG *us)
{
	static LARGE_INTEGER freq;
	LARGE_INTEGER now;
	ULONGLONG count, f;

	if (freq.QuadPart <= 0) {
		if (!QueryPerformanceFrequency(&freq) || freq.QuadPart <= 0)
			return 0;
	}
	if (!QueryPerformanceCounter(&now) || now.QuadPart < 0)
		return 0;

	f = (ULONGLONG)freq.QuadPart;
	count = (ULONGLONG)now.QuadPart;
	*us = (count / f) * 1000000 + (count % f) * 1000000 / f;
	return 1;
}

unsigned int plat_get_ticks_ms(void)
{
	ULONGLONG us;

	if (perf_counter_us(&us))
		return (unsigned int)(us / 1000);
	return GetTickCount();
}

unsigned int plat_get_ticks_us(void)
{
	ULONGLONG us;

	if (perf_counter_us(&us))
		return (unsigned int)us;
	return GetTickCount() * 1000;
}

void plat_sleep_ms(int ms)
{
	Sleep(ms);
}

int plat_wait_event(int *fds_hnds, int count, int timeout_ms)
{
	return -1;
}

static int get_module_dir(char *dst, int len)
{
	DWORD n;
	int i;

	if (!dst || len <= 0)
		return 0;

	n = GetModuleFileName(NULL, dst, len);
	if (n == 0) {
		dst[0] = 0;
		return 0;
	}
	if (n >= (DWORD)len)
		n = (DWORD)len - 1;
	dst[n] = 0;

	for (i = (int)n; i > 0 && dst[i - 1] != '\\'; i--)
		;
	if (i == 0) {
		dst[0] = 0;
		return 0;
	}

	dst[i] = 0;
	return i;
}

int plat_get_root_dir(char *dst, int len)
{
	return get_module_dir(dst, len);
}

int plat_get_skin_dir(char *dst, int len)
{
	int ml, ret;

	if (!dst || len <= 0)
		return 0;

	ml = get_module_dir(dst, len);
	ret = snprintf(dst + ml, len - ml, "skin\\");
	if (ret < 0 || ret >= len - ml) {
		dst[0] = 0;
		return 0;
	}
	return ml + ret;
}

int plat_get_data_dir(char *dst, int len)
{
	return plat_get_root_dir(dst, len);
}

void *plat_mmap(unsigned long addr, size_t size, int need_exec, int is_fixed)
{
	void *ptr;
	unsigned long old;

	ptr = VirtualAlloc(NULL, size, MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE);
	if (ptr && need_exec)
		VirtualProtect(ptr, size, PAGE_EXECUTE_READWRITE, &old);
	return ptr;
}

void plat_munmap(void *ptr, size_t size)
{
	VirtualFree(ptr, 0, MEM_RELEASE);
}

void *plat_mremap(void *ptr, size_t oldsize, size_t newsize)
{
	void *ret = plat_mmap(0, newsize, 0, 0);
	if (ret != NULL) {
		memcpy(ret, ptr, oldsize);
		plat_munmap(ptr, oldsize);
	}
	return ret;
}

int   plat_mem_set_exec(void *ptr, size_t size)
{
	unsigned long old;

	return -(VirtualProtect(ptr, size, PAGE_EXECUTE_READWRITE, &old) == 0);
}

// other
void lprintf(const char *fmt, ...)
{
  char buf[512];
  va_list val;

  va_start(val, fmt);
  vsnprintf(buf, sizeof(buf), fmt, val);
  va_end(val);
  OutputDebugString(buf);
  printf("%s", buf);
}

// missing from mingw32
int scandir(const char *dir, struct dirent ***namelist, int (*select)(const struct dirent *), int (*compar)(const struct dirent **, const struct dirent **)) {
    HANDLE handle;
    WIN32_FIND_DATA info;
    char path[MAX_PATH];
    struct dirent **entries = NULL;
    size_t count = 0;
    int i;

    if (dir == NULL || *dir == '\0') {
        // on top level give a list of available drives
        DWORD drives = GetLogicalDrives();
        if (drives == 0) return -1;

        entries = malloc(sizeof(*entries) * 26);
        if (!entries) return -1;

        for (i = 0; i < 26; ++i) {
            int type;

            if (!(drives & (1 << i)))
                continue;

            snprintf(path, MAX_PATH, "%c:\\", 'A' + i);
            type = GetDriveTypeA(path);
            if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_UNKNOWN)
                continue;

            struct dirent *entry = (struct dirent *)malloc(sizeof(struct dirent));
            if (!entry)
                goto err;

            snprintf(entry->d_name, MAX_PATH, "%c:", 'A' + i);
            entry->d_type = DT_DIR;

            if (!select || select(entry))
                entries[count++] = entry;
            else
                free(entry);
        }
    } else {

        // create a list of objects in the directory
        snprintf(path, sizeof(path), "%s\\*", dir);
        handle = FindFirstFile(path, &info);
        if (handle == INVALID_HANDLE_VALUE)
            return -1;

        do {
            struct dirent *entry = (struct dirent *)malloc(sizeof(struct dirent));
            if (!entry) {
                FindClose(handle);
                goto err;
            }

            strcpy(entry->d_name, info.cFileName);
            entry->d_type = (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? DT_DIR : DT_REG;

            if (!select || select(entry)) {
                struct dirent **_entries = realloc(entries, (count + 1) * sizeof(struct dirent *));
                if (!_entries) goto err;
                entries = _entries;
                entries[count++] = entry;
            } else
                free(entry);
        } while (FindNextFile(handle, &info));

        FindClose(handle);
    }

    // Sort entries if a comparison function is provided
    if (compar) {
        qsort(entries, count, sizeof(struct dirent *), (int (*)(const void *, const void *))compar);
    }

    *namelist = entries;
    return count;

err:
    if (entries) {
        while (count > 0)
            if (entries[--count])
                free(entries[count]);
        free(entries);
    }
    return -1;
}

int alphasort(const struct dirent **a, const struct dirent **b) {
    return strcmp((*a)->d_name, (*b)->d_name);
}
