// The game's memory: guest addresses 0 to 0x1200FFFF, the first piece of its 4 GB (ps2.h says why it is an array of the image, and
// mem_reserve in ps2.cpp what becomes of it). Alone in this file, which never touches it: here its size is known to the compiler,
// and an address past it (the scratchpad's, 0x70000000 on) must not be worked out where that is known.
