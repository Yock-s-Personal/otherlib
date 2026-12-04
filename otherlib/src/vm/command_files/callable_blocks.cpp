/**
 * \file vm/command_files/callable_blocks.cpp
 **/
#include "vm/command_files/callable_blocks.hpp"

#include <cstring>

#include "vm/command_device.hpp"
#include "vm/command_files/ocmd_debug_info.hpp"
#include "vm/command_files/ocmd_headers.hpp"

namespace other {
  namespace {

    constexpr size_t kLongestText = 0xFFFF;

    void put_u16(ostd::vector<uint8_t>& bytes, uint16_t value) {
      bytes.push_back(static_cast<uint8_t>(value & 0xFF));
      bytes.push_back(static_cast<uint8_t>(value >> 8));
    }

    void put_text(ostd::vector<uint8_t>& bytes, const std::string_view text) {
      const size_t length = std::min(text.size(), kLongestText);
      put_u16(bytes, static_cast<uint16_t>(length));
      bytes.insert(bytes.end(), text.begin(), text.begin() + length);
    }

    /// reads from the front of bytes and moves it on. false when there is not enough left
    bool take_u16(std::span<const uint8_t>& bytes, uint16_t& value) {
      if (bytes.size() < 2) {
        return false;
      }
      value = static_cast<uint16_t>(bytes[0] | (bytes[1] << 8));
      bytes = bytes.subspan(2);
      return true;
    }

    bool take_text(std::span<const uint8_t>& bytes, std::string& text) {
      uint16_t length = 0;
      if (!take_u16(bytes, length) || bytes.size() < length) {
        return false;
      }
      text.assign(reinterpret_cast<const char*>(bytes.data()), length);
      bytes = bytes.subspan(length);
      return true;
    }

  }  // namespace

  std::string_view callable_kind_name(callable_kind kind) {
    switch (kind) {
      case callable_kind::FUNCTION: return "function";
      case callable_kind::EVENT: return "event";
      case callable_kind::SCENE_EXIT: return "exit";
      case callable_kind::SCENE_ENTER: return "enter";
      case callable_kind::MAIN: return "main";
      default: return "unknown";
    }
  }

  namespace obin_callables {

    ostd::vector<uint8_t> encode(std::span<const callable_block> blocks) {
      ostd::vector<uint8_t> rows;
      for (const callable_block& block : blocks) {
        rows.push_back(static_cast<uint8_t>(block.kind));
        put_u16(rows, block.address);
        put_text(rows, block.key);
        put_text(rows, block.other);
        OTHER_ASSERT(block.takes.size() <= command_device::kMaxArguments, "A callable block takes at most {} values, not {}.", command_device::kMaxArguments, block.takes.size());
        rows.push_back(static_cast<uint8_t>(block.takes.size()));
        for (const device_value_kind kind : block.takes) {
          rows.push_back(static_cast<uint8_t>(kind));
        }
        OTHER_ASSERT(block.names.size() == block.takes.size(), "A callable block has a name for each value it takes: {} names for {} values.", block.names.size(), block.takes.size());
        for (const std::string& name : block.names) {
          put_text(rows, name);
        }
      }

      callable_section_header header;
      header.size = static_cast<uint32_t>(sizeof(callable_section_header) + rows.size());
      header.count = static_cast<uint32_t>(blocks.size());

      ostd::vector<uint8_t> section;
      section.reserve(header.size);
      const uint8_t* header_bytes = reinterpret_cast<const uint8_t*>(&header);
      section.insert(section.end(), header_bytes, header_bytes + sizeof(callable_section_header));
      section.insert(section.end(), rows.begin(), rows.end());
      return section;
    }

    opt<ostd::vector<callable_block>> decode(std::span<const uint8_t> section) {
      if (section.size() < sizeof(callable_section_header)) {
        return std::nullopt;
      }
      callable_section_header header;
      std::memcpy(&header, section.data(), sizeof(callable_section_header));
      if (std::memcmp(header.signature, "OCAL", 4) != 0 || header.version != kCallableSectionVersion || header.size != section.size()) {
        return std::nullopt;
      }

      ostd::vector<callable_block> blocks;
      std::span<const uint8_t> rows = section.subspan(sizeof(callable_section_header));
      for (uint32_t i = 0; i < header.count; ++i) {
        if (rows.empty()) {
          return std::nullopt;
        }
        callable_block block;
        const uint8_t kind = rows[0];
        rows = rows.subspan(1);
        if (kind < static_cast<uint8_t>(callable_kind::FUNCTION) || kind > static_cast<uint8_t>(callable_kind::MAIN)) {
          return std::nullopt;
        }
        block.kind = static_cast<callable_kind>(kind);
        if (!take_u16(rows, block.address) || !take_text(rows, block.key) || !take_text(rows, block.other) || rows.empty()) {
          return std::nullopt;
        }
        const size_t taken = rows[0];
        rows = rows.subspan(1);
        if (taken > command_device::kMaxArguments || rows.size() < taken) {
          return std::nullopt;
        }
        for (size_t p = 0; p < taken; ++p) {
          if (rows[p] > static_cast<uint8_t>(device_value_kind::OBJECT_LIST)) {
            return std::nullopt;
          }
          block.takes.push_back(static_cast<device_value_kind>(rows[p]));
        }
        rows = rows.subspan(taken);
        for (size_t p = 0; p < taken; ++p) {
          std::string name;
          if (!take_text(rows, name)) {
            return std::nullopt;
          }
          block.names.push_back(std::move(name));
        }
        blocks.push_back(std::move(block));
      }
      /// nothing may follow the last row
      if (!rows.empty()) {
        return std::nullopt;
      }
      return blocks;
    }

  }  // namespace obin_callables

  std::span<const uint8_t> obin_callable_bytes(const std::span<const uint8_t> file) {
    if (file.size() < sizeof(ocmd_file_header)) {
      return {};
    }
    ocmd_file_header header;
    std::memcpy(&header, file.data(), sizeof(ocmd_file_header));
    if (header.prog_header.has_callables_flag == 0) {
      return {};
    }

    /// it is the last section: what is left after the program, its names and its assets
    const size_t before = sizeof(ocmd_file_header) + obin_program_bytes(file).size() + obin_debug_bytes(file).size() + obin_asset_bytes(file).size();
    return before <= file.size() ? file.subspan(before) : std::span<const uint8_t>{};
  }

}  // namespace other
