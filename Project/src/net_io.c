#if defined(__FreeBSD__) && !defined(__BSD_VISIBLE)
#define __BSD_VISIBLE 1
#endif
#include "net_io.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#if defined(__linux__)
#include <sys/sendfile.h>
#elif defined(__FreeBSD__)
#include <sys/uio.h>
#endif

bool net_set_nonblocking(int fd)
{
	const int flags = fcntl(fd, F_GETFL, 0);
	if (flags < 0)
	{
		return false;
	}
	return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool net_set_cloexec(int fd)
{
	const int flags = fcntl(fd, F_GETFD, 0);
	if (flags < 0)
	{
		return false;
	}
	return fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == 0;
}

#if defined(__linux__)

const char *net_sendfile_backend_name(void)
{
	return "sendfile-linux";
}

ssize_t net_sendfile(int out_fd, int in_fd, off_t *offset, size_t count)
{
	if (offset == nullptr || count == 0)
	{
		return 0;
	}
	return sendfile(out_fd, in_fd, offset, count);
}

#elif defined(__FreeBSD__)

const char *net_sendfile_backend_name(void)
{
	return "sendfile-freebsd";
}

ssize_t net_sendfile(int out_fd, int in_fd, off_t *offset, size_t count)
{
	if (offset == nullptr || count == 0)
	{
		return 0;
	}
	off_t sbytes = 0;
	const int rc = sendfile(in_fd, out_fd, *offset, count, nullptr, &sbytes, 0);
	if (sbytes > 0)
	{
		*offset += sbytes;
		return (ssize_t)sbytes;
	}
	if (rc == 0)
	{
		return 0;
	}
	return -1;
}

#else

enum { FALLBACK_CHUNK_SIZE = 16384 };

const char *net_sendfile_backend_name(void)
{
	return "pread-send-fallback";
}

ssize_t net_sendfile(int out_fd, int in_fd, off_t *offset, size_t count)
{
	if (offset == nullptr || count == 0)
	{
		return 0;
	}
	char buf[FALLBACK_CHUNK_SIZE];
	const size_t to_read = (count < sizeof(buf)) ? count : sizeof(buf);
	const ssize_t nread = pread(in_fd, buf, to_read, *offset);
	if (nread <= 0)
	{
		return nread;
	}
	const ssize_t nsent = send(out_fd, buf, (size_t)nread, 0);
	if (nsent > 0)
	{
		*offset += (off_t)nsent;
	}
	return nsent;
}

#endif
