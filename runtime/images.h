#pragma once
// ARM64 ELF records shared by the Linux and Darwin loaders.
struct Eh{ u8 id[16]; u16 type,mach; u32 ver; u64 entry,phoff,shoff; u32 flags; u16 ehsize,phsize,phnum,shsize,shnum,shstr; };
struct Ph{ u32 type,flags; u64 off,va,pa,fsz,msz,align; };
struct Img{ u64 entry,phdr,base; int phnum; char interp[200]; };
