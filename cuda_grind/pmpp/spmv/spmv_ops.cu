#include <__clang_cuda_runtime_wrapper.h>
#include <atomic>
#include <cuda/atomic>

/*
 * spmv using the COO format
 */

// COORDINATE FORMAT
struct COOMatrix {
  unsigned int numRows;
  unsigned int numCols;
  unsigned int numNonZeros;
  unsigned int *rowIdx; // Device pointer: array of length numNonzeros
  unsigned int *colIdx; // Device pointer: array of length numNonzeros
  float *value;         // Device pointer: array of length numNonzeros
};

/*
 * x -> device pointer to the dense input vector x that we are multiplying the
 * matrix b y -> device pointer to the dense output vector y where the
 * accumulated dot products are stored
 */
__global__ void spmv_coo_kernel(COOMatrix cooMatrix, const float *x, float *y) {
  unsigned int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < cooMatrix.numNonZeros) {
    unsigned int row = cooMatrix.rowIdx[i];
    unsigned int col = cooMatrix.colIdx[i];
    float value = cooMatrix.value[i];

    // we wrap the output y[row]  in device scoped  atomic ref and accumulate
    // to prevent multiple threads from updating the same output element
    cuda::atomic_ref<float, cuda::thread_scope_device> y_ref(y[row]);
    y_ref.fetch_add(x[col] * value, cuda::memory_order_relaxed);
  }
}

/*
 * CSR (Compresses Sparse Row Format) -> assign work by row
 * solves the atomic update problem (serialization) byh changing how  the work
 * is assigned, one thread per roow, uses less storage
 */
struct CSRMatrix {
  unsigned int numRows;
  unsigned int numCols;
  unsigned int numNonZeros;
  unsigned int *rowPtrs;
  float *value;
  unsigned int *colIdx;
};

__global__ void spmv_csr_kernel(CSRMatrix csrMatrix,
                                const float *__restrict__ x, float *y) {
  unsigned int row = blockIdx.x * blockDim.x + threadIdx.x;
  if (row < csrMatrix.numRows) {
    float sum = 0.0f;
    for (unsigned int i = csrMatrix.rowPtrs[row];
         i < csrMatrix.rowPtrs[row + 1]; ++i) {
      unsigned int col = csrMatrix.colIdx[i];
      float value = csrMatrix.value[i];

      // retrieves corresponding element from vector x, multiplies it by the
      // matrix value and adds the product to the thread's private accumulator
      sum += x[col] * value;
    }
    y[row] += sum;
  }
}

/*
 * ELL FORMAT -- ELLPACK FORMAT, a sparse matrix storage format that pads every
 * row to the maximum number of non-zero elements in any row and stores the
 * resulting data and column index arrays in column-major order.
 * 
 * improve memory coalescing
 *
 * in column ordering due to transposition of matrix, t = i * numRows + row,
 * also we must transpose the colIdx also
 */
struct ELLMatrix {
  unsigned int numRows;
  unsigned int numCols;
  unsigned int maxNnzPerRow; // Maximum non-zeros across all rows (width of
                             // padded 2D grid)
  unsigned int *nnzPerRow;
  unsigned int *colIdx;
  float *value;
};

__global__ void spmv_ell_kernel(ELLMatrix ellMatrix,
                                const float *__restrict__ x, float *y) {
  unsigned int row = blockIdx.x * blockDim.x + threadIdx.x;
  if (row < ellMatrix.numRows) {
    float sum = 0.0f;
    for (unsigned int t = 0; t < ellMatrix.nnzPerRow[row]; ++t) {
      unsigned int i = t * ellMatrix.nnzPerRow[row] + row;
      unsigned int col = ellMatrix.colIdx[i];
      float value = ellMatrix.value[i];

      sum += x[col] * value;
    }
    y[row] = sum;
  }
}


/*
 * Compressed Sparse Column Format
 */
