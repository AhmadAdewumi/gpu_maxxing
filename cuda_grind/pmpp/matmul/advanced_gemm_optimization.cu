
#include <__clang_cuda_runtime_wrapper.h>
#include <driver_types.h>
#define bM 128
#define bN 128
// reduction tile width
#define bK 16
#define tN 8
#define tM 8

#define NUM_THREADS_PER_BLOCK 256

// set all elements in array to 0, __forceinlint__ ->  tells the CUDA compiler
// to paste this function's code directly wherever it is called, instead of
// performing a standard function call
__device__ __forceinline__ void clear(float C_r[][tN], unsigned int m,
                                      unsigned int n) {
#pragma unroll
  for (unsigned int row = 0; row < m; ++row) {
#pragma unroll
    for (unsigned int col = 0; col < n; ++col) {
      C_r[row][col] = 0.0f;
    }
  }
}
// load input tiles from global mem to shared mem
/*The function takes
as parameters the starting address T of the tile in the original
matrix in global memory, the leading dimension1 (lda) of the tile, and the
boundaries (maxRow and maxCol) of the tile in the original matrix. It also takes
the starting address of the tile to be stored in shared memory (T_s), its
leading dimension (ldas), and its size (height and width)
*/
__device__ __forceinline__ void load_tile(float *T, unsigned int lda,
                                          unsigned int maxRow,
                                          unsigned int maxCol, float *T_s,
                                          unsigned int ldas, unsigned int width,
                                          unsigned int height) {
  unsigned int rowsPerSubtile = NUM_THREADS_PER_BLOCK / width;
  unsigned int numsSubtiles = height / rowsPerSubtile;

#pragma unroll
  for (unsigned int subTile = 0; subTile < numsSubtiles; ++subTile) {
    unsigned int row = subTile * rowsPerSubtile + threadIdx.x / width;
    unsigned int col = threadIdx.x % width;

    // One possible optimization to this function is to use vector loads so that
    // each thread would load four elements in a single instruction
    if (row < maxRow && col < maxCol) {
      T_s[row * ldas + col] = T[row * lda + col];
    } else {
      T_s[row * ldas + col] = 0.0f;
    }
  }
}

/*
 * tM ->	Thread output height
 tN	-> Thread output width
 bK->	Reduction dimension
 &A_s[tRow*bK]	-> Starting position of this thread's A rows
 bK	A row stride
 &B_s[tCol] ->	Starting position of this thread's B columns
 bN	B row stride
 C_r ->	Thread's output accumulator	8 × 8
 */
__device__ __forceinline__ void mm(unsigned int m, unsigned int n,
                                   unsigned int k, float *a, unsigned int lda,
                                   float *b, unsigned int ldb, float C[][tN]) {
#pragma unroll
  for (unsigned int row = 0; row < m; ++row) {
#pragma unroll
    for (unsigned int col = 0; col < n; ++col) {
#pragma unroll
      for (unsigned int i = 0; i < k; ++i) {
        C[row][col] += a[row * lda + i] * b[i * ldb + col];
      }
    }
  }
}

__device__ __forceinline__ void
mm_register_tiled_version(unsigned int m, unsigned int n, unsigned int k,
                          float *a, unsigned int lda, float *b,
                          unsigned int ldb, float C[][tN]) {
#pragma unroll
  for (unsigned int i = 0; i < k; ++i) {
    // load A (input values) strips to register
    float a_r[tM];
    for (unsigned int row = 0; row < m; ++row) {
      a_r[row] = a[row * lda + i];
    }

    // load b strips into registers
    float b_r[tN];
    for (unsigned int col = 0; col < n; ++col) {
      b_r[col] = b[i * ldb + col];
    }
#pragma unroll
    for (unsigned int row = 0; row < m; ++row) {
#pragma unroll
      for (unsigned int col = 0; col < n; ++col) {
        C[row][col] += a_r[row] * b_r[col];
      }
    }
  }
}

__device__ __forceinline__ void writeTile(float *c, unsigned int ldc,
                                          unsigned int maxRow,
                                          unsigned int maxCol, float C_r[][tN],
                                          unsigned int m, unsigned int n) {
  for (unsigned int row = 0; row < m; ++row) {
    for (unsigned int col = 0; col < n; ++col) {
      if (row < maxRow && col < maxCol) {
        c[row * ldc + col] = C_r[row][col];
      }
    }
  }
}

__global__ void mm_tiled_kernel_coarsened(float *A, float *B, float *C,
                                          unsigned int M, unsigned int N,
                                          unsigned int K) {
  // identifying the block's output tile
  unsigned int bRow = blockIdx.y * bM;
  unsigned int bCol = blockIdx.x * bN;

  // identify the thread's tile within the block
  unsigned int tilesPerBlockX = bN / tN; // int the horiz. direction
  unsigned int ty =
      threadIdx.x / tilesPerBlockX; // increases adter every 16 threads
  unsigned int tx = threadIdx.y / tilesPerBlockX; // cycles from 0 to 15

  unsigned int tRow = ty * tM;
  unsigned int tCol = tx * tN;

  // init output tile, r-> register tile, where to keep the running result while
  // we process the input tiles
  float C_r[tM][tN];
  clear(C_r, tM, tN);

  // iterating over the input tiles, we process in chunks of bK
  // (K + bK - 1)/bK -> interger cielind division, It ensures we also process a
  // final incomplete tile when K isn't divisible by 16
  for (unsigned int tile = 0; tile < (K + bK - 1) / bK; ++tile) {
    // load input tiles into shared memory
    // e.g A_s[128 * 16];  // 2,048 floats
    // B_s[16 * 128];  // 2,048 floats, output C will be C[128][128]
    // 
    // to avoid bank conflict, add one padding column
    // __shared__ float A_s[bM * (bK + 1)];
    __shared__ float A_s[bM * bK];
    __shared__ float B_s[bK * bN];

    /*
     * loading A and B tiles into shared memory
     * The first call loads a 128 × 16 tile from A into A_s
     * The second call loads a 16 × 128 tile from B into B_s
     */
    load_tile(&A[bRow * K + tile * bK], K, M - bRow, K - tile * bK, &A_s[0], bK,
              bM, bK);
    load_tile(&B[tile * bK * N + bCol], N, K - tile * bK, N - bCol, &B_s[0], bN,
              bK, bN);
    __syncthreads();

    // after all is loaded, then we can perform out matmul
    // // Compute with shared memory tiles
    mm(tM, tN, bK, &A_s[tRow * bK], bK, &B_s[tCol], bN, C_r);
    __syncthreads();
  }

  // write output tile, moving results from shared mem to global mem
  // This calculates where the thread's output tile begins in the original
  // matrix C
  float *c = &C[(bRow + tRow) * N + bCol + tCol];
  unsigned int maxRow = (bRow + tRow < M) ? (M - (bRow + tRow)) : 0;
  unsigned int maxCol = (bCol + tCol < N) ? (N - (bCol + tCol)) : 0;
  writeTile(c, N, maxRow, maxCol, C_r, tM, tN);
}
