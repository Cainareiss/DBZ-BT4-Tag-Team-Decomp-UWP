/* BT4decomp PS5 SDL backend contract. */
#pragma once

#include <SDL3/SDL.h>
#include "ps5_abi.h"

const char *Bt4PS5_DataPath(void);
void Bt4PS5_ProcessSetup(void);
void Bt4PS5_Exit(int status) __attribute__((noreturn));
void Bt4PS5_MissingSymbol(const char *name) __attribute__((noreturn));
void Bt4PS5_PollGamepads(void);
void Bt4PS5_CloseGamepads(void);
