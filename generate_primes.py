#!/usr/bin/env python3
"""Find the nth prime using segmented Sieve of Eratosthenes."""

import sys
import math


def segmented_sieve_nth_prime(n: int) -> int:
    """
    Find the nth prime using segmented Sieve of Eratosthenes.
    
    Uses a segment-based approach to efficiently find the nth prime
    without storing all primes in memory.
    """
    if n <= 0:
        raise ValueError("n must be positive")
    
    # Approximate upper bound using Rosser's theorem
    # nth prime ~ n * (ln n + n log n)
    if n <= 55:
        small_primes = [2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53]
        return small_primes[n - 1]
    
    # Better approximation: nth prime ~ n * (ln n + ln log n)
    # Add margin for safety
    estimate = int(n * (math.log(n) + math.log(math.log(n))))
    estimate = max(estimate + int(n * 0.1), estimate * 2)
    
    # Precompute small primes for sieving
    small_primes = []
    is_prime = [True] * (estimate + 1)
    is_prime[0] = is_prime[1] = False
    
    for i in range(2, int(math.sqrt(estimate)) + 1):
        if is_prime[i]:
            small_primes.append(i)
            for j in range(i * i, estimate + 1, i):
                is_prime[j] = False
    
    count = 0
    segment_size = 1000000  # Larger segment
    
    start = 0
    while count < n:
        end = min(start + segment_size, estimate + 1)
        
        # Create sieve for this segment
        is_prime = [True] * (end - start)
        
        # Sieve with small primes
        for p in small_primes:
            if p * p >= end:
                break
            # Find first multiple of p in this segment
            first_multiple = max(p * p, ((start + p - 1) // p) * p)
            for multiple in range(first_multiple, end, p):
                is_prime[multiple - start] = False
        
        # Count primes in this segment
        for i in range(start, end):
            if is_prime[i - start]:
                count += 1
                if count == n:
                    return i
        
        start = end


def main():
    if len(sys.argv) != 2:
        print("Usage: python generate_primes.py <n>")
        print("  Find the nth prime number")
        sys.exit(1)
    
    try:
        n = int(sys.argv[1])
    except ValueError:
        print("Error: n must be an integer")
        sys.exit(1)
    
    if n < 1:
        print("Error: n must be >= 1")
        sys.exit(1)
    
    result = segmented_sieve_nth_prime(n)
    print(f"The {n}th prime number is: {result}")
    
    return result


if __name__ == "__main__":
    main()
