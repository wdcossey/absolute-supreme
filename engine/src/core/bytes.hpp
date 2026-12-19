#pragma once
// Bounds-checked little-endian reader for the game's binary files. Every read past the end throws
// FormatError, so a truncated or foreign file fails loudly instead of reading garbage.
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace supreme {

static_assert(std::endian::native == std::endian::little, "the readers assume a little-endian host");

struct FormatError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

class ByteReader {
 public:
  explicit ByteReader(std::span<const std::uint8_t> data) : data_(data) {}

  std::size_t offset() const noexcept { return pos_; }
  std::size_t size() const noexcept { return data_.size(); }
  std::size_t remaining() const noexcept { return data_.size() - pos_; }
  bool atEnd() const noexcept { return pos_ == data_.size(); }

  void seek(std::size_t offset) {
    if (offset > data_.size()) fail(offset - pos_);
    pos_ = offset;
  }
  void skip(std::size_t n) {
    need(n);
    pos_ += n;
  }

  template <typename T>
  T read() {
    static_assert(std::is_trivially_copyable_v<T>);
    need(sizeof(T));
    T value;
    std::memcpy(&value, data_.data() + pos_, sizeof(T));
    pos_ += sizeof(T);
    return value;
  }
  std::uint8_t u8() { return read<std::uint8_t>(); }
  std::uint16_t u16() { return read<std::uint16_t>(); }
  std::uint32_t u32() { return read<std::uint32_t>(); }
  std::int32_t i32() { return read<std::int32_t>(); }
  float f32() { return read<float>(); }

  // A view of the next n bytes, advancing past them.
  std::span<const std::uint8_t> bytes(std::size_t n) {
    need(n);
    auto view = data_.subspan(pos_, n);
    pos_ += n;
    return view;
  }

 private:
  void need(std::size_t n) const {
    if (n > remaining()) fail(n);
  }
  [[noreturn]] void fail(std::size_t n) const {
    throw FormatError("read of " + std::to_string(n) + " bytes at offset " + std::to_string(pos_) +
                      " runs past the end (" + std::to_string(data_.size()) + " bytes)");
  }

  std::span<const std::uint8_t> data_;
  std::size_t pos_ = 0;
};

}  // namespace supreme
