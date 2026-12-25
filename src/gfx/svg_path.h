#pragma once

#include <d2d1.h>
#include <wrl/client.h>

#include <string_view>

namespace flux::gfx {

Microsoft::WRL::ComPtr<ID2D1PathGeometry> svg_path_geometry(std::string_view data, ID2D1Factory* factory);

}
