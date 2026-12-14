// Per libstdc++ statica compilata su glibc 2.36 e target con glibc 2.34.
#include <sodium.h>
unsigned int __wrap_arc4random(void) { return randombytes_random(); }
