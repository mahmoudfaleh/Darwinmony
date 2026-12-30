#include "link.h"
static int clientSocket;
static int connectMock(){return dup(clientSocket);}
EXPORT void setClient(int fd){clientSocket=fd;}
#define d_connect connectMock
#include "../drivers/vulkan/malegles.cc"
