//
// Created by ash on 9/01/24.
// Updated by Logan C. sometime in late 2024 - early 2025.
//

#ifndef __LATTE_IPC_H
#define __LATTE_IPC_H

typedef enum LatteIPCCmds {
    LT_IPC_CMD_NONE = 0x00000000,
    LT_IPC_CMD_PRINT_SHORT = 0x01000000,
    LT_IPC_CMD_ENABLE_DMA = 0x02000000,
    LT_IPC_CMD_POWEROFF = 0xCAFE0001,
    LT_IPC_CMD_REBOOT = 0xCAFE0002,
    LT_IPC_CMD_DMA_VER = 0xCAFE0004,
    // All DMA only messages will start with "FF"
    LT_IPC_CMD_DMA_CHALLENGE = 0xFF000001,
    LT_IPC_CMD_PRINT_LONG = 0xFF000002
} latte_ipc_cmd_t;

typedef struct LatteIPCMessage {
    u32 command;
    // Everything below here is only used for DMA IPC mode.
    void* buffer;
    u32 len;
    // Space for generic data that can be used by future IPC commands.
    u32 priv[16];
    // Calculated using crc32le
    u32 checksum;
} latte_ipc_msg_t;

typedef enum LatteIPCResponse {
    LT_IPC_RES_NONE = 0,
    LT_IPC_RES_OK = 1 << 24,
    LT_IPC_RES_ERR_STARBUCK = 2 << 24,
    LT_IPC_RES_ERR_ESPRESSO = 3 << 24
} latte_ipc_response_t;

typedef enum ErrorCodes {
    LT_IPC_INVALID_MSG_POINTER = 1,
    LT_IPC_UNUSED,
    LT_IPC_INVALID_BUFFER,
    LT_IPC_INVALID_CHALLENGE_RESPONSE,
    LT_IPC_NOT_A_CHALLENGE,
    LT_IPC_DMA_NOT_ENABLED,
    LT_IPC_BAD_CHECKSUM,
    LT_IPC_UNUSED_2,
    LT_IPC_NO_COMMAND,
    LT_IPC_INVALID_COMMAND,
    LT_IPC_DEPRECATED,
    LT_IPC_SEND_ERROR
} latte_ipc_err_code_t;

void latteipc_init(void);
u32 latteipc_starbuck_msg(volatile latte_ipc_msg_t* msg);
void latteipc_format_response(char* buf, size_t len, u32 response);
void latteipc_ipi_cpu(int cpu);
void latteipc_setup_ipis(void);
bool latteipc_get_dma(void);

#ifdef CONFIG_PPC_EARLY_DEBUG_LATTEIPC
void latteipc_init_early(void);
#endif

#endif //__LATTE_IPC_H
