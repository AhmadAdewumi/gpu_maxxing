#include "../filter/filter_impls.cu"

__global__ void parallel_odd_even_sort(unsigned int *data,
                                       unsigned int *hasChanged, unsigned int N,
                                       unsigned int isOddStep) {
  unsigned int i =
      2 * (blockIdx.x * blockDim.x + threadIdx.x) + (isOddStep ? 1 : 0);

  if (i < N - 1) {
    if (data[i] > data[i + 1]) {
      unsigned int temp = data[i];
      data[i] = data[i + 1];
      data[i + 1] = temp;

      *hasChanged = 1;
    }
  }
}

/*
 * PARALLEL READIX SORT
 */
__global__ void parallel_radix_sort(unsigned int *input, unsigned int *output,
                                    unsigned int *bits, unsigned int N,
                                    unsigned int iter) {
  unsigned int i = blockIdx.x * blockDim.x + threadIdx.x;
  unsigned int key, bit;

  // loading the inputs
  if (i < N) {
    key = input[i];
    // extract the selected bit, convert to dec, shift bits right and perform
    // bitwise AND
    //  iter changes because each radix examines a different bit
    bit = (key >> iter) & 1;
    bits[i] = bit;
  }

  // we perform a grid wise exclusive scan
  // gridExclusiveScan(bits, N);

  // read the result
  if (i < N) {
    unsigned int numOnesBefore = bits[i];
    unsigned int numOnesTotal = bits[N];
    unsigned int destination =
        (bit == 0) ? (i - numOnesBefore) : (N - numOnesTotal + numOnesBefore);

    output[destination] = key;
  }
}
