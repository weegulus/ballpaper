# C and C++ arithmetic

Review products in application code, tests and bundled dependencies before
finishing a change. For a wider result, widen an operand **before the first
multiplication**. For example, use `static_cast<std::size_t>(width) * height * 4`
for validated image dimensions. Assigning an `int` product to `size_t` or casting
the completed product is too late. Check the bounds of untrusted dimensions
before converting to unsigned or allocating memory.

CI fails on `cpp/integer-multiplication-cast-to-long`. Keep the full scan enabled.
For bundled WebP, patch the source through `subprojects/libwebp.wrap` and test
from a fresh extraction as described in `vendor/webp/README.md`.
