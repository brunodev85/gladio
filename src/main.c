#include <sys/socket.h>
#include <sys/un.h>
#include <errno.h>
#include <sys/mman.h>

#include "gladio.h"
#include "gl_context.h"

int serverFd = -1;
ArrayBuffer outputBuffer = {0};
ArrayBuffer inputBuffer = {0};
SparseArray glxContexts = {0};
thread_local GLContext* currentGLContext = NULL;

static SparseArray cachedStrings = {0};

char* getCachedString(int name) {
    return SparseArray_get(&cachedStrings, name);
}

char* putCachedString(int name, char* string, int length) {
    char* cachedString = malloc(length + 1);
    memcpy(cachedString, string, length);
    cachedString[length] = '\0';
    SparseArray_put(&cachedStrings, name, cachedString);
    return cachedString;
}

void prepareVertexAttribsForDraw(GLint first, GLsizei count, const void* indices, GLenum indexType, GLint basevertex) {
    GLClientState* clientState = currentGLContext->clientState;
    if (indexType != GL_NONE) {
        GLBuffer* elementArrayBuffer = GLBuffer_getBound(GL_ELEMENT_ARRAY_BUFFER);
        if (elementArrayBuffer) {
            ArrayBuffer_putInt(&outputBuffer, (uint64_t)indices);
            indices = elementArrayBuffer->mappedData + (uint64_t)indices;
        }
        else ArrayBuffer_putBytes(&outputBuffer, indices, count * sizeofGLType(indexType));
        
        if (!clientState->needsPrepareVertexAttribsForDraw) return;

        int indexCount = 0;
        for (int i = 0; i < clientState->vao->maxEnabledAttribs; i++) {
            GLVertexAttrib* vertexAttrib = &clientState->vao->attribs[i];
            if (vertexAttrib->enabled && vertexAttrib->pointer) {
                if (indexCount == 0) {
                    GLuint range[2];
                    getDrawIndicesRange(indices, count, indexType, basevertex, range);
                    indexCount = range[1] + 1;
                }
                ArrayBuffer_putInt(&outputBuffer, indexCount * vertexAttrib->stride);
                ArrayBuffer_putBytes(&outputBuffer, vertexAttrib->pointer, indexCount * vertexAttrib->stride);
            }
        }
    }
    else {
        if (!clientState->needsPrepareVertexAttribsForDraw) return;
        
        for (int i = 0; i < clientState->vao->maxEnabledAttribs; i++) {
            GLVertexAttrib* vertexAttrib = &clientState->vao->attribs[i];
            if (vertexAttrib->enabled && vertexAttrib->pointer) {
                ArrayBuffer_putInt(&outputBuffer, (first + count) * vertexAttrib->stride);
                ArrayBuffer_putBytes(&outputBuffer, vertexAttrib->pointer, (first + count) * vertexAttrib->stride);
            }
        }
    }
}

bool setupRingBuffers(GLContext* context) {
    if (context->serverRing && context->clientRing) return true;

    int shmFds[2] = {-1, -1};
    int numFds;
    recv_fds(serverFd, shmFds, &numFds, NULL, 0);
    if (numFds != 2) goto error;
    
    context->serverRing = RingBuffer_create(shmFds[0], SERVER_RING_BUFFER_SIZE);
    if (!context->serverRing) goto error;
    
    context->clientRing = RingBuffer_create(shmFds[1], CLIENT_RING_BUFFER_SIZE);
    if (!context->clientRing) goto error;
    
    CLOSEFD(shmFds[0]);
    CLOSEFD(shmFds[1]);
    return true;
    
error:
    if (context->serverRing) {
        RingBuffer_free(context->serverRing);
        context->serverRing = NULL;
    }
    if (context->clientRing) {
        RingBuffer_free(context->clientRing);
        context->clientRing = NULL;
    }
    CLOSEFD(shmFds[0]);
    CLOSEFD(shmFds[1]);    
    return false;
}

static int gladioServerConnect() {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_un server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sun_family = AF_LOCAL;

    strncpy(server_addr.sun_path, X11_SERVER_PATH, sizeof(server_addr.sun_path) - 1);

    int res;
    do {
        res = 0;
        if (connect(fd, (struct sockaddr*)&server_addr, sizeof(struct sockaddr_un)) < 0) res = -errno;
    } 
    while (res == -EINTR);    

    if (res < 0) {
        close(fd);
        return -1;
    }

    return fd;
}

static bool sendX11AuthRequest() {
    char requestData[12] = {0};
    *(short*)(requestData + 2) = 11;
    
    int result;
    result = sock_write(serverFd, requestData, 12);
    if (result != 12) return false;
    
    char replyData[8] = {0};
    result = sock_read(serverFd, replyData, 8);
    if (result != 8) return false;
    
    int additionalDataLength = *(short*)(replyData + 6) * 4;
    char additionalData[additionalDataLength];
    result = sock_read(serverFd, additionalData, additionalDataLength);
    if (result != additionalDataLength) return false;
    
    return true;
}

bool gladioInitOnce() {
    if (serverFd == -1) {
        serverFd = gladioServerConnect();
        
        if (!sendX11AuthRequest()) {
            CLOSEFD(serverFd);
            return false;
        }
    }
    return serverFd > 0;    
}