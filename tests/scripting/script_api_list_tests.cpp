/**
 * \file tests/scripting/script_api_list_tests.cpp
 *
 * the three ways a script asks the engine, held against one list of them:
 * tests/resources/script-api.toml. the device table gives its rows, C# its public types
 * and members, Lua the functions of its tables, and each is in the list or the test says
 * which is not; and what the list names is there
 **/
#include <algorithm>
#include <fstream>
#include <map>
#include <set>

#include <toml++/toml.h>

#include "script_api_tests.hpp"

namespace other {

  class script_api_list_tests : public script_api_test {
   protected:
    using names = std::set<std::string>;

    constexpr static const char* kList = "tests/resources/script-api.toml";

    struct device_entry {
      /// the C# classes that stand beside the device
      names types;
      /// a row and the C# members that do what it does
      std::map<std::string, names> rows;
      /// a row C# has nothing for
      names no_csharp;
      /// a member of those classes no row does
      names csharp_only;
    };

    struct api_list {
      std::map<std::string, device_entry> devices;
      /// a C# type that stands beside no device
      names other_types;
      /// a Lua function that is not under a row's name, and the row it is
      std::map<std::string, std::string> lua_rows;
      /// one that C# has and no row does, and the C# member or type
      std::map<std::string, std::string> lua_csharp;
      names lua_only;
      /// what is wrong with the list itself
      std::vector<std::string> wrong;
    };

    /// 'Time.Scale = "why"' is a table in a table to the reader; this is it as it was written
    static void flat(const toml::table& table, const std::string& before, std::map<std::string, const toml::node*>& into) {
      for (const auto& [key, node] : table) {
        const std::string name = before.empty() ? std::string{ key.str() } : before + "." + std::string{ key.str() };
        if (const toml::table* inner = node.as_table(); inner != nullptr) {
          flat(*inner, name, into);
          continue;
        }
        into[name] = &node;
      }
    }

    static std::map<std::string, const toml::node*> flat(const toml::node_view<const toml::node> view) {
      std::map<std::string, const toml::node*> into;
      if (const toml::table* table = view.as_table(); table != nullptr) {
        flat(*table, "", into);
      }
      return into;
    }

    static api_list read_list() {
      api_list list;
      toml::table file;
      try {
        file = toml::parse_file(kList);
      } catch (const toml::parse_error& error) {
        list.wrong.push_back(std::format("{} could not be read: {}", kList, error.description()));
        return list;
      }

      const toml::table& root = file;
      names reasons;
      names reasons_used;
      if (const toml::table* table = root["reasons"].as_table(); table != nullptr) {
        for (const auto& [key, node] : *table) {
          reasons.emplace(key.str());
        }
      }
      /// a reason is its own words, or '@name' for one of [reasons]
      const auto why = [&](const std::string& of, const toml::node* node) -> void {
        const opt<std::string> text = node->value<std::string>();
        if (!text.has_value() || text->empty()) {
          list.wrong.push_back(std::format("{} has no reason", of));
          return;
        }
        if (!text->starts_with("@")) {
          return;
        }
        reasons_used.insert(text->substr(1));
        if (!reasons.contains(text->substr(1))) {
          list.wrong.push_back(std::format("{} gives the reason {}, which [reasons] does not have", of, *text));
        }
      };

      if (const toml::table* devices = root["device"].as_table(); devices != nullptr) {
        for (const auto& [key, node] : *devices) {
          const std::string name{ key.str() };
          device_entry& entry = list.devices[name];
          const toml::node_view<const toml::node> device{ node };
          if (const toml::array* types = device["csharp"].as_array(); types != nullptr) {
            for (const toml::node& type : *types) {
              entry.types.insert(type.value_or(std::string{}));
            }
          }
          for (const auto& [row, members] : flat(device["rows"])) {
            names& held = entry.rows[row];
            if (const toml::array* several = members->as_array(); several != nullptr) {
              for (const toml::node& member : *several) {
                held.insert(member.value_or(std::string{}));
              }
            } else {
              held.insert(members->value_or(std::string{}));
            }
          }
          for (const auto& [row, reason] : flat(device["no-csharp"])) {
            entry.no_csharp.insert(row);
            why(std::format("[device.{}.no-csharp] {}", name, row), reason);
          }
          for (const auto& [member, reason] : flat(device["csharp-only"])) {
            entry.csharp_only.insert(member);
            why(std::format("[device.{}.csharp-only] {}", name, member), reason);
          }
        }
      }
      for (const auto& [type, reason] : flat(root["csharp-types"])) {
        list.other_types.insert(type);
        why(std::format("[csharp-types] {}", type), reason);
      }
      for (const auto& [function, row] : flat(root["lua"]["rows"])) {
        list.lua_rows[function] = row->value_or(std::string{});
      }
      for (const auto& [function, member] : flat(root["lua"]["csharp"])) {
        list.lua_csharp[function] = member->value_or(std::string{});
      }
      for (const auto& [function, reason] : flat(root["lua"]["only"])) {
        list.lua_only.insert(function);
        why(std::format("[lua.only] {}", function), reason);
      }

      for (const std::string& reason : reasons) {
        if (!reasons_used.contains(reason)) {
          list.wrong.push_back(std::format("[reasons] {} is given by nothing", reason));
        }
      }
      return list;
    }

    /// every row of every device but the tests' own, as 'time.set_scale'
    static names rows(const bool only_those_lua_has = false) {
      names found;
      for (uint16_t id = 0; id < command_bus::kMaxDevices; ++id) {
        const command_device* device = bus().find_device(static_cast<uint8_t>(id));
        if (device == nullptr || device->device_name() == "tell") {
          continue;
        }
        for (const function_descriptor& row : device->functions()) {
          if (only_those_lua_has && (row.program_only || row.run == nullptr)) {
            continue;
          }
          found.insert(std::format("{}.{}", device->device_name(), row.name));
        }
      }
      return found;
    }

    static names device_names() {
      names found;
      for (const std::string& row : rows()) {
        found.insert(row.substr(0, row.find('.')));
      }
      return found;
    }

    struct csharp_api {
      names types;
      names members;
    };

    /// what the scripting assembly has, read from it by a probe
    csharp_api csharp_has() {
      csharp_api found;
      const filepath listing = std::filesystem::temp_directory_path() / "other-script-api-csharp.txt";
      std::error_code ec;
      std::filesystem::remove(listing, ec);
      if (csharp<int32_t>("ApiListProbe", "Write") <= 0) {
        return found;
      }
      std::ifstream file{ listing };
      for (std::string line; std::getline(file, line);) {
        if (!line.empty() && line.back() == '\r') {
          line.pop_back();
        }
        if (line.starts_with("T ")) {
          found.types.insert(line.substr(2));
        } else if (line.starts_with("M ")) {
          found.members.insert(line.substr(2));
        }
      }
      return found;
    }

    static std::string type_of(const std::string& member) {
      const size_t dot = member.rfind('.');
      return dot == std::string::npos ? std::string{} : member.substr(0, dot);
    }

    /// the tables of Other that Lua's own files make. a device's is found from the bus
    constexpr static const char* kLuaTables[] = { "String", "File", "DotnetTypes", "Scene", "SceneObject", "Driver", "Console", "Menus", "Events", "Project", "Windows" };

    names lua_tables() {
      names tables{ std::begin(kLuaTables), std::end(kLuaTables) };
      for (const std::string& device : device_names()) {
        tables.insert(lua_device_table(device));
      }
      return tables;
    }

    /// every function a script reaches through Other, as 'Scene.Find', 'Other.After',
    ///  'Events.Rows.On' and 'Behavior.Field'. a name that begins with '_' is not a script's
    names lua_has() {
      std::string tables;
      for (const std::string& table : lua_tables()) {
        tables += std::format("\"{}\", ", table);
      }
      const std::string walk = R"lua(
        local function walk(label, held)
          --- a table of Lua's own is one made from another: what it is made from is its as well
          for _ = 1, 4
          do
            if type(held) ~= "table"
            then
              return
            end
            for name, value in pairs(held)
            do
              if type(name) == "string" and type(value) == "function" and name:sub(1, 1) ~= "_"
              then
                Other:Tell():Text(label .. "." .. name)
              end
            end
            local made_from = getmetatable(held)
            held = made_from ~= nil and made_from.__index ~= held and made_from.__index or nil
          end
        end
        walk("Other", Other)
        for _, name in ipairs({ )lua" +
        tables + R"lua( })
        do
          local held = Other[name](Other)
          walk(name, held)
          if type(held) == "table"
          then
            walk(name .. ".Rows", rawget(held, "Rows"))
          end
        end
        walk("Behavior", getmetatable(getmetatable(Other.Behavior("ApiListWalk")).__index))
      )lua";
      const std::vector<std::string> told = lua_tells(walk);
      names found{ told.begin(), told.end() };
      /// the way to a table is not a function of it
      for (const std::string& table : lua_tables()) {
        found.erase("Other." + table);
      }
      found.erase("Other.Tell");
      found.erase("Other.Editor");
      return found;
    }

    /// a row as Lua spells it: 'time.set_scale' is 'Time.SetScale'
    static std::string lua_spelling(const std::string& row) {
      const size_t dot = row.find('.');
      return lua_device_table(row.substr(0, dot)) + "." + lua_row_name(row.substr(dot + 1));
    }

    /// the object's own methods that are rows of 'object' and 'transform'
    static names object_methods() {
      names found;
      for (const char* name : { "object", "transform" }) {
        const command_device* device = bus().find_device_by_name(name);
        if (device == nullptr) {
          continue;
        }
        for (const function_descriptor& row : device->functions()) {
          if (!row.program_only && row.run != nullptr && !row.params.empty() && row.params.front().kind == device_value_kind::OBJECT) {
            found.insert("SceneObject." + lua_row_name(row.name));
          }
        }
      }
      return found;
    }

    static std::string joined(const std::vector<std::string>& wrong) {
      std::string text = std::format("{} wrong against {}:", wrong.size(), kList);
      for (const std::string& line : wrong) {
        text += "\n  " + line;
      }
      return text;
    }

    /// what was found, written for whoever brings the list up to date
    static void write_found(const std::string_view name, const names& found) {
      std::ofstream file{ std::filesystem::temp_directory_path() / std::format("other-script-api-found-{}.txt", name), std::ios::trunc };
      for (const std::string& line : found) {
        file << line << "\n";
      }
    }
  };

  TEST_F(script_api_list_tests, the_list_reads_and_every_reason_it_names_is_written) {
    const api_list list = read_list();
    EXPECT_TRUE(list.wrong.empty()) << joined(list.wrong);
    EXPECT_FALSE(list.devices.empty());
  }

  TEST_F(script_api_list_tests, every_row_has_its_csharp_or_the_reason_it_has_none) {
    const api_list list = read_list();
    const names found = rows();
    const csharp_api csharp = csharp_has();
    ASSERT_FALSE(csharp.members.empty()) << "the probe gave nothing of C#";
    write_found("rows", found);
    std::vector<std::string> wrong;

    for (const std::string& row : found) {
      const size_t dot = row.find('.');
      const auto device = list.devices.find(row.substr(0, dot));
      if (device == list.devices.end()) {
        wrong.push_back(std::format("the row {} is of a device the list does not have", row));
        continue;
      }
      const std::string name = row.substr(dot + 1);
      const bool paired = device->second.rows.contains(name);
      const bool reasoned = device->second.no_csharp.contains(name);
      if (paired == reasoned) {
        wrong.push_back(std::format("the row {} is {}", row, paired ? "given a C# member and a reason it has none" : "not in the list"));
      }
    }
    for (const auto& [device, entry] : list.devices) {
      for (const auto& [row, members] : entry.rows) {
        if (!found.contains(device + "." + row)) {
          wrong.push_back(std::format("the list has the row {}.{}, and the device does not", device, row));
        }
        for (const std::string& member : members) {
          if (!csharp.members.contains(member)) {
            wrong.push_back(std::format("the row {}.{} is given {}, which C# does not have", device, row, member));
          }
        }
      }
      for (const std::string& row : entry.no_csharp) {
        if (!found.contains(device + "." + row)) {
          wrong.push_back(std::format("the list has the row {}.{}, and the device does not", device, row));
        }
      }
    }
    EXPECT_TRUE(wrong.empty()) << joined(wrong);
  }

  TEST_F(script_api_list_tests, every_csharp_type_and_every_member_beside_a_device_is_in_the_list) {
    const api_list list = read_list();
    const csharp_api csharp = csharp_has();
    ASSERT_FALSE(csharp.types.empty()) << "the probe gave nothing of C#";
    names both = csharp.types;
    for (const std::string& member : csharp.members) {
      both.insert("  " + member);
    }
    write_found("csharp", both);
    std::vector<std::string> wrong;

    /// a type beside a device, the devices it stands beside, and the members a row is given
    std::map<std::string, names> beside;
    names of_a_row;
    for (const auto& [device, entry] : list.devices) {
      for (const std::string& type : entry.types) {
        beside[type].insert(device);
        if (!csharp.types.contains(type)) {
          wrong.push_back(std::format("[device.{}] names the C# type {}, which there is not", device, type));
        }
      }
      for (const auto& [row, members] : entry.rows) {
        of_a_row.insert(members.begin(), members.end());
      }
    }

    for (const std::string& type : csharp.types) {
      const bool stands = beside.contains(type);
      const bool reasoned = list.other_types.contains(type);
      if (stands == reasoned) {
        wrong.push_back(std::format("the C# type {} is {}", type, stands ? "beside a device and in [csharp-types]" : "not in the list"));
      }
    }
    for (const std::string& type : list.other_types) {
      if (!csharp.types.contains(type)) {
        wrong.push_back(std::format("[csharp-types] has {}, which there is not", type));
      }
    }

    for (const std::string& member : csharp.members) {
      const auto devices = beside.find(type_of(member));
      if (devices == beside.end()) {
        continue;
      }
      bool reasoned = false;
      for (const std::string& device : devices->second) {
        reasoned = reasoned || list.devices.at(device).csharp_only.contains(member);
      }
      const bool paired = of_a_row.contains(member);
      if (paired == reasoned) {
        wrong.push_back(std::format("the C# member {} is {}", member, paired ? "given to a row and to csharp-only" : "not in the list"));
      }
    }
    for (const auto& [device, entry] : list.devices) {
      for (const std::string& member : entry.csharp_only) {
        if (!csharp.members.contains(member)) {
          wrong.push_back(std::format("[device.{}.csharp-only] has {}, which C# does not have", device, member));
        } else if (!entry.types.contains(type_of(member))) {
          wrong.push_back(std::format("[device.{}.csharp-only] has {}, whose type the device does not name", device, member));
        }
      }
    }
    EXPECT_TRUE(wrong.empty()) << joined(wrong);
  }

  TEST_F(script_api_list_tests, every_lua_function_is_a_row_or_in_the_list) {
    const api_list list = read_list();
    const names every_row = rows();
    const names found = lua_has();
    ASSERT_FALSE(found.empty());
    ASSERT_FALSE(found.begin()->starts_with("lua raised")) << *found.begin();
    const csharp_api csharp = csharp_has();
    write_found("lua", found);
    std::vector<std::string> wrong;

    /// a row is in Lua under its name, or beside the function Lua's own file has there
    names of_rows = object_methods();
    for (const std::string& row : rows(true)) {
      const std::string spelled = lua_spelling(row);
      of_rows.insert(spelled);
      if (!found.contains(spelled)) {
        wrong.push_back(std::format("the row {} is not in Lua as {}", row, spelled));
      }
      const size_t dot = spelled.find('.');
      of_rows.insert(spelled.substr(0, dot) + ".Rows" + spelled.substr(dot));
    }

    for (const std::string& function : found) {
      if (of_rows.contains(function)) {
        continue;
      }
      const size_t places = (list.lua_rows.contains(function) ? 1 : 0) + (list.lua_csharp.contains(function) ? 1 : 0) + (list.lua_only.contains(function) ? 1 : 0);
      if (places != 1) {
        wrong.push_back(std::format("the Lua function {} is {}", function, places == 0 ? "not in the list" : "in the list more than once"));
      }
    }
    for (const auto& [function, row] : list.lua_rows) {
      if (!found.contains(function)) {
        wrong.push_back(std::format("[lua.rows] has {}, which Lua does not have", function));
      }
      if (!every_row.contains(row)) {
        wrong.push_back(std::format("[lua.rows] gives {} the row {}, which there is not", function, row));
      }
    }
    for (const auto& [function, member] : list.lua_csharp) {
      if (!found.contains(function)) {
        wrong.push_back(std::format("[lua.csharp] has {}, which Lua does not have", function));
      }
      if (!csharp.members.contains(member) && !csharp.types.contains(member)) {
        wrong.push_back(std::format("[lua.csharp] gives {} the C# {}, which there is not", function, member));
      }
    }
    for (const std::string& function : list.lua_only) {
      if (!found.contains(function)) {
        wrong.push_back(std::format("[lua.only] has {}, which Lua does not have", function));
      }
    }
    EXPECT_TRUE(wrong.empty()) << joined(wrong);
  }

}  // namespace other
