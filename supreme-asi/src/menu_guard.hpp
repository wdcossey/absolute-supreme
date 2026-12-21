#pragma once

namespace supreme::menu {

// Guards Main_Menu's Change_Page against pages instant play never loaded (#48). Call at WinMain time.
void install();

}  // namespace supreme::menu
