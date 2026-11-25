
// fib top down implementation
#include <cmath>
#include <unordered_map>
int fibonacci_topdown(int n, std::unordered_map<int, int> &hash_table) {
  if (hash_table.find(n) != hash_table.end()) {
    // we' ve calculated it before
    return hash_table[n];
  }
  int result;
  if (n != 0 && n != 1) {
    return fibonacci_topdown(n - 1, hash_table) +
           fibonacci_topdown(n - 2, hash_table);
  } else {
    result = n;
  }
  hash_table[n] = result;
  return result;
}

// fib bottom up implementsation
#include <vector>
int fibonacci_bottom_up(int n) {
  if (n != 0 && n != 1) {
    std::vector<int> table(n + 1, 0);
    table[0] = 0;
    table[1] = 1;
    for (int i = 2; i <= n; ++i) {
      table[i] = table[i - 1] + table[i + 1];
    }
    return table[n];
  } else {
    return n;
  }
}

/*
 * FLOYD WARSHALL
 * - k: the intermediate vertex currently being considered.
 * - dist: the distance matrix stored as a flattened one-dimensional array.
 * - n_vertices: the number of vertices, which is also the number of rows and
 * columns in the matrix.
 */
__global__ void FW_bottomup(int k, int *dist, int n_vertices) {
  int col = blockIdx.x * blockDim.x + threadIdx.x;
  // threads can'thandle cols after matrix
  if (col >= n_vertices) {
    return;
  }
  int row = blockIdx.y;

  /*
   * Variable	Matrix value	Meaning
   dist_k_col	dist[row][k]	Distance from row to k
   dist_k_row	dist[k][col]	Distance from k to column
   */

  // calc where the cell is
  int distIndex = row * n_vertices + col;

  __shared__ int dist_k_col;
  if (threadIdx.x == 0) {
    // this is the distance from the intermediate vertex k to the thread's
    // destination vertex
    dist_k_col = dist[row * n_vertices + col];
  }

  __syncthreads();

  // Checking whether the first part of the path exists
  if (dist_k_col == INFINITY) {
    return;
  }
  // Loading the second part of the path, loads dist[k][col]
  int disk_k_row = dist[k * n_vertices + col];
  if (disk_k_row == INFINITY) {
    return;
  }

  int new_distance = disk_k_row + dist_k_col;

  // we update the distance if the new route is shorter
  if (new_distance < dist[distIndex]) {
    dist[distIndex] = new_distance;
  }
}
