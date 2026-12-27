#include "poller.h"
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>

#if defined(__FreeBSD__) || defined(__APPLE__) || defined(__OpenBSD__) || defined(__NetBSD__)

#include <sys/event.h>
#include <sys/time.h>

struct poller
{
	int kq;
	struct kevent *ev_buf;
	size_t capacity;
};

const char *poller_backend_name(void)
{
	return "kqueue";
}

poller_t *poller_create(size_t capacity)
{
	if (capacity == 0)
	{
		return nullptr;
	}
	poller_t *p = calloc(1, sizeof(*p));
	if (p == nullptr)
	{
		return nullptr;
	}
	p->ev_buf = calloc(capacity, sizeof(*p->ev_buf));
	if (p->ev_buf == nullptr)
	{
		free(p);
		return nullptr;
	}
	p->kq = kqueue();
	if (p->kq < 0)
	{
		free(p->ev_buf);
		free(p);
		return nullptr;
	}
	p->capacity = capacity;
	return p;
}

void poller_destroy(poller_t *p)
{
	if (p == nullptr)
	{
		return;
	}
	if (p->kq >= 0)
	{
		close(p->kq);
	}
	free(p->ev_buf);
	free(p);
}

static bool kq_apply(int kq, int fd, short filter, unsigned short flags, void *user_data)
{
	struct kevent ev;
	EV_SET(&ev, (uintptr_t)fd, filter, flags, 0, 0, user_data);
	return kevent(kq, &ev, 1, nullptr, 0, nullptr) == 0;
}

bool poller_add(poller_t *p, int fd, unsigned int events, void *user_data)
{
	if (p == nullptr || fd < 0)
	{
		return false;
	}
	bool ok = true;
	if ((events & POLLER_READ) != 0)
	{
		ok = ok && kq_apply(p->kq, fd, EVFILT_READ, EV_ADD | EV_ENABLE, user_data);
	}
	if ((events & POLLER_WRITE) != 0)
	{
		ok = ok && kq_apply(p->kq, fd, EVFILT_WRITE, EV_ADD | EV_ENABLE, user_data);
	}
	return ok;
}

bool poller_mod(poller_t *p, int fd, unsigned int events, void *user_data)
{
	if (p == nullptr || fd < 0)
	{
		return false;
	}
	bool ok = true;
	if ((events & POLLER_READ) != 0)
	{
		ok = ok && kq_apply(p->kq, fd, EVFILT_READ, EV_ADD | EV_ENABLE, user_data);
	}
	else
	{
		(void)kq_apply(p->kq, fd, EVFILT_READ, EV_DELETE, nullptr);
	}
	if ((events & POLLER_WRITE) != 0)
	{
		ok = ok && kq_apply(p->kq, fd, EVFILT_WRITE, EV_ADD | EV_ENABLE, user_data);
	}
	else
	{
		(void)kq_apply(p->kq, fd, EVFILT_WRITE, EV_DELETE, nullptr);
	}
	return ok;
}

bool poller_del(poller_t *p, int fd)
{
	if (p == nullptr || fd < 0)
	{
		return false;
	}
	(void)kq_apply(p->kq, fd, EVFILT_READ, EV_DELETE, nullptr);
	(void)kq_apply(p->kq, fd, EVFILT_WRITE, EV_DELETE, nullptr);
	return true;
}

int poller_wait(poller_t *p, poller_event_t *out, int max_events, int timeout_ms)
{
	if (p == nullptr || out == nullptr || max_events <= 0)
	{
		errno = EINVAL;
		return -1;
	}
	const size_t limit =
	    ((size_t)max_events < p->capacity) ? (size_t)max_events : p->capacity;
	struct timespec ts;
	const struct timespec *ts_ptr = nullptr;
	if (timeout_ms >= 0)
	{
		ts.tv_sec = timeout_ms / 1000;
		ts.tv_nsec = (long)(timeout_ms % 1000) * 1000000L;
		ts_ptr = &ts;
	}
	const int n = kevent(p->kq, nullptr, 0, p->ev_buf, (int)limit, ts_ptr);
	if (n <= 0)
	{
		return n;
	}
	for (int i = 0; i < n; i++)
	{
		unsigned int ev = 0;
		if (p->ev_buf[i].filter == EVFILT_READ)
		{
			ev |= POLLER_READ;
		}
		if (p->ev_buf[i].filter == EVFILT_WRITE)
		{
			ev |= POLLER_WRITE;
		}
		if ((p->ev_buf[i].flags & EV_EOF) != 0)
		{
			ev |= POLLER_HUP;
		}
		if ((p->ev_buf[i].flags & EV_ERROR) != 0)
		{
			ev |= POLLER_ERR;
		}
		out[i].fd = (int)p->ev_buf[i].ident;
		out[i].events = ev;
		out[i].user_data = p->ev_buf[i].udata;
	}
	return n;
}

#elif defined(__linux__)

#include <sys/epoll.h>

struct poller
{
	int epfd;
	struct epoll_event *ev_buf;
	size_t capacity;
};

const char *poller_backend_name(void)
{
	return "epoll";
}

poller_t *poller_create(size_t capacity)
{
	if (capacity == 0)
	{
		return nullptr;
	}
	poller_t *p = calloc(1, sizeof(*p));
	if (p == nullptr)
	{
		return nullptr;
	}
	p->ev_buf = calloc(capacity, sizeof(*p->ev_buf));
	if (p->ev_buf == nullptr)
	{
		free(p);
		return nullptr;
	}
	p->epfd = epoll_create1(EPOLL_CLOEXEC);
	if (p->epfd < 0)
	{
		free(p->ev_buf);
		free(p);
		return nullptr;
	}
	p->capacity = capacity;
	return p;
}

void poller_destroy(poller_t *p)
{
	if (p == nullptr)
	{
		return;
	}
	if (p->epfd >= 0)
	{
		close(p->epfd);
	}
	free(p->ev_buf);
	free(p);
}

static uint32_t to_epoll_mask(unsigned int events)
{
	uint32_t mask = 0;
	if ((events & POLLER_READ) != 0)
	{
		mask |= EPOLLIN;
	}
	if ((events & POLLER_WRITE) != 0)
	{
		mask |= EPOLLOUT;
	}
	return mask;
}

bool poller_add(poller_t *p, int fd, unsigned int events, void *user_data)
{
	if (p == nullptr || fd < 0)
	{
		return false;
	}
	struct epoll_event ev = {
	    .events = to_epoll_mask(events),
	    .data = {.ptr = user_data},
	};
	return epoll_ctl(p->epfd, EPOLL_CTL_ADD, fd, &ev) == 0;
}

bool poller_mod(poller_t *p, int fd, unsigned int events, void *user_data)
{
	if (p == nullptr || fd < 0)
	{
		return false;
	}
	struct epoll_event ev = {
	    .events = to_epoll_mask(events),
	    .data = {.ptr = user_data},
	};
	return epoll_ctl(p->epfd, EPOLL_CTL_MOD, fd, &ev) == 0;
}

bool poller_del(poller_t *p, int fd)
{
	if (p == nullptr || fd < 0)
	{
		return false;
	}
	return epoll_ctl(p->epfd, EPOLL_CTL_DEL, fd, nullptr) == 0 || errno == ENOENT || errno == EBADF;
}

int poller_wait(poller_t *p, poller_event_t *out, int max_events, int timeout_ms)
{
	if (p == nullptr || out == nullptr || max_events <= 0)
	{
		errno = EINVAL;
		return -1;
	}
	const size_t limit =
	    ((size_t)max_events < p->capacity) ? (size_t)max_events : p->capacity;
	const int n = epoll_wait(p->epfd, p->ev_buf, (int)limit, timeout_ms);
	if (n <= 0)
	{
		return n;
	}
	for (int i = 0; i < n; i++)
	{
		unsigned int ev = 0;
		const uint32_t rev = p->ev_buf[i].events;
		if ((rev & EPOLLIN) != 0)
		{
			ev |= POLLER_READ;
		}
		if ((rev & EPOLLOUT) != 0)
		{
			ev |= POLLER_WRITE;
		}
		if ((rev & EPOLLERR) != 0)
		{
			ev |= POLLER_ERR;
		}
		if ((rev & (EPOLLHUP | EPOLLRDHUP)) != 0)
		{
			ev |= POLLER_HUP;
		}
		out[i].fd = -1;
		out[i].events = ev;
		out[i].user_data = p->ev_buf[i].data.ptr;
	}
	return n;
}

#else

#include <poll.h>

typedef struct poll_slot
{
	void *user_data;
} poll_slot_t;

struct poller
{
	struct pollfd *fds;
	poll_slot_t *slots;
	size_t count;
	size_t capacity;
};

const char *poller_backend_name(void)
{
	return "poll";
}

poller_t *poller_create(size_t capacity)
{
	if (capacity == 0)
	{
		return nullptr;
	}
	poller_t *p = calloc(1, sizeof(*p));
	if (p == nullptr)
	{
		return nullptr;
	}
	p->fds = calloc(capacity, sizeof(*p->fds));
	p->slots = calloc(capacity, sizeof(*p->slots));
	if (p->fds == nullptr || p->slots == nullptr)
	{
		free(p->fds);
		free(p->slots);
		free(p);
		return nullptr;
	}
	p->capacity = capacity;
	p->count = 0;
	return p;
}

void poller_destroy(poller_t *p)
{
	if (p == nullptr)
	{
		return;
	}
	free(p->fds);
	free(p->slots);
	free(p);
}

static short to_poll_mask(unsigned int events)
{
	short mask = 0;
	if ((events & POLLER_READ) != 0)
	{
		mask |= POLLIN;
	}
	if ((events & POLLER_WRITE) != 0)
	{
		mask |= POLLOUT;
	}
	return mask;
}

bool poller_add(poller_t *p, int fd, unsigned int events, void *user_data)
{
	if (p == nullptr || fd < 0 || p->count >= p->capacity)
	{
		return false;
	}
	const size_t idx = p->count++;
	p->fds[idx].fd = fd;
	p->fds[idx].events = to_poll_mask(events);
	p->fds[idx].revents = 0;
	p->slots[idx].user_data = user_data;
	return true;
}

bool poller_mod(poller_t *p, int fd, unsigned int events, void *user_data)
{
	if (p == nullptr || fd < 0)
	{
		return false;
	}
	for (size_t i = 0; i < p->count; i++)
	{
		if (p->fds[i].fd == fd)
		{
			p->fds[i].events = to_poll_mask(events);
			p->slots[i].user_data = user_data;
			return true;
		}
	}
	return false;
}

bool poller_del(poller_t *p, int fd)
{
	if (p == nullptr || fd < 0)
	{
		return false;
	}
	for (size_t i = 0; i < p->count; i++)
	{
		if (p->fds[i].fd == fd)
		{
			const size_t last = p->count - 1;
			if (i != last)
			{
				p->fds[i] = p->fds[last];
				p->slots[i] = p->slots[last];
			}
			p->count--;
			return true;
		}
	}
	return true;
}

int poller_wait(poller_t *p, poller_event_t *out, int max_events, int timeout_ms)
{
	if (p == nullptr || out == nullptr || max_events <= 0)
	{
		errno = EINVAL;
		return -1;
	}
	const int ready = poll(p->fds, (nfds_t)p->count, timeout_ms);
	if (ready <= 0)
	{
		return ready;
	}
	int emitted = 0;
	for (size_t i = 0; i < p->count && emitted < max_events; i++)
	{
		const short rev = p->fds[i].revents;
		if (rev == 0)
		{
			continue;
		}
		unsigned int ev = 0;
		if ((rev & POLLIN) != 0)
		{
			ev |= POLLER_READ;
		}
		if ((rev & POLLOUT) != 0)
		{
			ev |= POLLER_WRITE;
		}
		if ((rev & POLLERR) != 0)
		{
			ev |= POLLER_ERR;
		}
		if ((rev & POLLHUP) != 0)
		{
			ev |= POLLER_HUP;
		}
		out[emitted].fd = p->fds[i].fd;
		out[emitted].events = ev;
		out[emitted].user_data = p->slots[i].user_data;
		emitted++;
	}
	return emitted;
}

#endif
