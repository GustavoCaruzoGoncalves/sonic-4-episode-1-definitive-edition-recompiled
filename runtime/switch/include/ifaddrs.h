#pragma once
#include <errno.h>
#include <net/if.h>
#include <netinet/in.h>
struct ifaddrs { struct ifaddrs* ifa_next; char* ifa_name; unsigned ifa_flags; struct sockaddr *ifa_addr, *ifa_netmask; };
static inline int getifaddrs(struct ifaddrs** list) { *list = 0; errno = ENOSYS; return -1; }
static inline void freeifaddrs(struct ifaddrs* list) { (void)list; }
