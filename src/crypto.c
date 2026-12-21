#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
#include <limits.h>
#include <tinx.h>

typedef union sha256_block {
	uint8_t u8[64];
	uint32_t u32[16];
	uint64_t u64[8];
} sha256_block_t;

typedef struct sha256_context {
	sha256_block_t block;
	FILE *file;
	size_t bits;
	int state;
} sha256_context_t;

#define SHA256_STATE_FILE     0
#define SHA256_STATE_PAD      1
#define SHA256_STATE_FINISHED 2

static uint32_t sha256_swap_u32(uint32_t x) {
	return ((x & 0xff000000) >> 24) | ((x & 0x00ff0000) >> 8) | ((x & 0x0000ff00) << 8) | ((x & 0x000000ff) << 24);
}

static uint64_t sha256_swap_u64(uint64_t x) {
	return sha256_swap_u32(x >> 32) | ((uint64_t)sha256_swap_u32(x) << 32);
}

static uint32_t sha256_shr(uint32_t x, int n) {
	return (x >> n);
}

static uint32_t sha256_rotr(uint32_t x, int n) {
	return (x >> n) | (x << (32 - n));
}

static uint32_t sha256_Ch(uint32_t x, uint32_t y, uint32_t z) {
	return (x & y) ^ (~x & z);
}

static uint32_t sha256_Maj(uint32_t x, uint32_t y, uint32_t z) {
	return (x & y) ^ (x & z) ^ (y & z);
}

static uint32_t sha256_SIG0(uint32_t x) {
	return sha256_rotr(x, 2) ^ sha256_rotr(x, 13) ^ sha256_rotr(x, 22);
}

static uint32_t sha256_SIG1(uint32_t x) {
	return sha256_rotr(x, 6) ^ sha256_rotr(x, 11) ^ sha256_rotr(x, 25);
}

static uint32_t sha256_sig0(uint32_t x) {
	return sha256_rotr(x, 7) ^ sha256_rotr(x, 18) ^ sha256_shr(x, 3);
}

static uint32_t sha256_sig1(uint32_t x) {
	return sha256_rotr(x, 17) ^ sha256_rotr(x, 19) ^ sha256_shr(x, 10);
}

static void sha256_padding(sha256_context_t *context, size_t start, size_t end) {
	for (size_t i = start; i < end; i++) {
		context->block.u8[i] = 0;
	}
}

static void sha256_finish_padding(sha256_context_t *context, size_t start) {
	sha256_padding(context, start, 56);
	context->block.u64[7] = sha256_swap_u64(context->bits);
	context->state = SHA256_STATE_FINISHED;
}

static bool sha256_get_block(sha256_context_t *context) {
	if (context->state == SHA256_STATE_FINISHED) return false;

	if (context->state == SHA256_STATE_PAD) {
		sha256_finish_padding(context, 0);
		return true;
	}

	size_t r = fread(context->block.u8, 1, sizeof(context->block.u8), context->file);
	context->bits += r * CHAR_BIT;

	if (r < 56) {
		// enought place to finish the padding in the currenr block

		// the bit before the padding
		context->block.u8[r] = 0x80;
		sha256_finish_padding(context, r + 1);
	} else if (r < 64) {
		// we'll need to finish the padding on the next blocj
		// the bit before the padding
		context->block.u8[r] = 0x80;
		sha256_padding(context, r + 1, 64);
		context->state = SHA256_STATE_PAD;
	}
	return true;
}

bool sha256_hash(FILE *file, sha256_hash_t *hash) {
	sha256_context_t context = {
		.file  = file,
		.state = SHA256_STATE_FILE,
	};

	uint32_t K[64] = {
		0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 
		0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
		0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
		0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
		0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
		0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
		0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 
		0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 
		0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
		0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
		0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
		0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
		0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
		0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 
		0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
		0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
    };
	
	hash->data[0] = 0x6a09e667;
	hash->data[1] = 0xbb67ae85;
	hash->data[2] = 0x3c6ef372;
	hash->data[3] = 0xa54ff53a;
	hash->data[4] = 0x510e527f;
	hash->data[5] = 0x9b05688c;
	hash->data[6] = 0x1f83d9ab;
	hash->data[7] = 0x5be0cd19;

	while (sha256_get_block(&context)) {
		uint32_t W[64];
		for (size_t t = 0; t <16; t++) {
			W[t] = sha256_swap_u32(context.block.u32[t]);
		}

		for (size_t t = 16; t < 64; t++) {
			W[t] = sha256_sig1(W[t - 2]) + W[t - 7] + sha256_sig0(W[t - 15]) + W[t - 16];
		}

		uint32_t a = hash->data[0];
		uint32_t b = hash->data[1];
		uint32_t c = hash->data[2];
		uint32_t d = hash->data[3];
		uint32_t e = hash->data[4];
		uint32_t f = hash->data[5];
		uint32_t g = hash->data[6];
		uint32_t h = hash->data[7];

		for (size_t t = 0; t < 64; t++) {
			uint32_t T1 = h + sha256_SIG1(e) + sha256_Ch(e, f, g) + K[t] + W[t];
			uint32_t T2 = sha256_SIG0(a) + sha256_Maj(a, b, c);
			h = g;
			g = f;
			f = e;
			e = d + T1;
			d = c;
			c = b;
			b = a;
			a = T1 + T2;
		}

		hash->data[0] += a;
		hash->data[1] += b;
		hash->data[2] += c;
		hash->data[3] += d;
		hash->data[4] += e;
		hash->data[5] += f;
		hash->data[6] += g;
		hash->data[7] += h;
	}
	if (ferror(file)) return false;
	return true;
}

int sha256_hash_print(char *buf, size_t buf_size, sha256_hash_t *hash) {
	return snprintf(buf, buf_size, 
			"%08x%08x%08x%08x%08x%08x%08x%08x",
			hash->data[0],
			hash->data[1],
			hash->data[2],
			hash->data[3],
			hash->data[4],
			hash->data[5],
			hash->data[6],
			hash->data[7]
	);
}

bool sha256_hash_check(sha256_hash_t *hash, const char *str) {
	char buf[65];
	sha256_hash_print(buf, sizeof(buf), hash);
	return !strcmp(buf, str);
}
