#pragma once
#include "disp.h"
namespace malegles {
enum Op:u32 {ClearColor=1,Clear,Viewport,NewShader,Source,Compile,ShaderStatus,NewProgram,
    Attach,BindAttribute,Link,ProgramStatus,Use,Draw,Read,DeleteShader,DeleteProgram,Finish,Error};
constexpr u32 MaxPayload=65536;
struct Packet {
    u32 op,args[4],length;
    u8 data[MaxPayload];
    u32 bytes()const{return 24+length;}
};
struct Reply {u32 result,error,length;u8 data[MaxPayload];};
static_assert(sizeof(Packet)==24+MaxPayload&&sizeof(Reply)==12+MaxPayload);
}
