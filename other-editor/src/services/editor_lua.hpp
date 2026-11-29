/**
 * \file services/editor_lua.hpp
 * the editor's services as a project's Lua reaches them: Other:Editor(). it is the
 * editor's own, as the services are, so a packaged game has none of it and
 * Other:Editor() is nil there
 **/
#ifndef OTHER_EDITOR_SERVICES_EDITOR_LUA_HPP
#define OTHER_EDITOR_SERVICES_EDITOR_LUA_HPP

namespace other {

  class project_lua;
  struct editor_services;

  /// puts Other:Editor() into a project's Lua state. called for each state as it is made;
  ///  what the state adds through it is the state's own and goes with it
  void bind_editor_lua(project_lua& made, editor_services& services);

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_EDITOR_LUA_HPP
