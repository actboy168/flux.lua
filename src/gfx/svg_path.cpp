#include "gfx/svg_path.h"

#include <d2d1helper.h>
#include <windows.h>

#include <cmath>
#include <cstdlib>

namespace flux::gfx {

namespace {

bool is_sep(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',';
}

bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

class svg_parser {
public:
    svg_parser(std::string_view data, ID2D1GeometrySink* sink)
        : data_(data), sink_(sink) {}

    bool run() {
        skip_sep();
        if (pos_ >= data_.size()) {
            return false;
        }
        char cmd = 0;
        while (true) {
            skip_sep();
            if (pos_ >= data_.size()) {
                break;
            }
            const char c = data_[pos_];
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
                cmd = c;
                ++pos_;
            } else if (cmd == 0) {
                return false;
            }
            if (!step(cmd)) {
                return false;
            }
        }
        finish_figure();
        return true;
    }

private:
    void skip_sep() {
        while (pos_ < data_.size() && is_sep(data_[pos_])) {
            ++pos_;
        }
    }

    bool number(float& out) {
        skip_sep();
        const size_t start = pos_;
        if (pos_ < data_.size() && (data_[pos_] == '+' || data_[pos_] == '-')) {
            ++pos_;
        }
        bool any = false;
        while (pos_ < data_.size() && is_digit(data_[pos_])) {
            ++pos_;
            any = true;
        }
        if (pos_ < data_.size() && data_[pos_] == '.') {
            ++pos_;
            while (pos_ < data_.size() && is_digit(data_[pos_])) {
                ++pos_;
                any = true;
            }
        }
        if (!any) {
            pos_ = start;
            return false;
        }
        if (pos_ < data_.size() && (data_[pos_] == 'e' || data_[pos_] == 'E')) {
            const size_t save = pos_;
            ++pos_;
            if (pos_ < data_.size() && (data_[pos_] == '+' || data_[pos_] == '-')) {
                ++pos_;
            }
            bool exp = false;
            while (pos_ < data_.size() && is_digit(data_[pos_])) {
                ++pos_;
                exp = true;
            }
            if (!exp) {
                pos_ = save;
            }
        }
        const std::string token(data_.substr(start, pos_ - start));
        out = std::strtof(token.c_str(), nullptr);
        return true;
    }

    bool flag(bool& out) {
        skip_sep();
        if (pos_ < data_.size() && (data_[pos_] == '0' || data_[pos_] == '1')) {
            out = data_[pos_] == '1';
            ++pos_;
            return true;
        }
        return false;
    }

    void finish_figure() {
        if (figure_open_) {
            sink_->EndFigure(D2D1_FIGURE_END_CLOSED);
            figure_open_ = false;
        }
    }

    void move_to(float x, float y) {
        finish_figure();
        cx_ = x;
        cy_ = y;
        sx_ = x;
        sy_ = y;
        sink_->BeginFigure(D2D1::Point2F(cx_, cy_), D2D1_FIGURE_BEGIN_FILLED);
        figure_open_ = true;
    }

    void ensure_figure() {
        if (!figure_open_) {
            move_to(cx_, cy_);
        }
    }

    void line_to(float x, float y) {
        ensure_figure();
        sink_->AddLine(D2D1::Point2F(x, y));
        cx_ = x;
        cy_ = y;
    }

    void cubic_to(float x1, float y1, float x2, float y2, float x, float y) {
        ensure_figure();
        const D2D1_BEZIER_SEGMENT segment = {
            D2D1::Point2F(x1, y1),
            D2D1::Point2F(x2, y2),
            D2D1::Point2F(x, y),
        };
        sink_->AddBezier(&segment);
        cx_ = x;
        cy_ = y;
        last_ctrl_x_ = x2;
        last_ctrl_y_ = y2;
    }

    void quad_to(float qx, float qy, float x, float y) {
        const float c1x = cx_ + (qx - cx_) * 2.0f / 3.0f;
        const float c1y = cy_ + (qy - cy_) * 2.0f / 3.0f;
        const float c2x = x + (qx - x) * 2.0f / 3.0f;
        const float c2y = y + (qy - y) * 2.0f / 3.0f;
        cubic_to(c1x, c1y, c2x, c2y, x, y);
        last_ctrl_x_ = qx;
        last_ctrl_y_ = qy;
    }

    void arc_to(float rx, float ry, float rotation, bool large, bool sweep, float x, float y) {
        ensure_figure();
        rx = std::fabs(rx);
        ry = std::fabs(ry);
        if (rx == 0.0f || ry == 0.0f) {
            sink_->AddLine(D2D1::Point2F(x, y));
        } else if (std::fabs(x - cx_) > 1e-6f || std::fabs(y - cy_) > 1e-6f) {
            D2D1_ARC_SEGMENT segment = {};
            segment.point = D2D1::Point2F(x, y);
            segment.size = D2D1::SizeF(rx, ry);
            segment.rotationAngle = rotation;
            segment.sweepDirection = sweep
                ? D2D1_SWEEP_DIRECTION_CLOCKWISE
                : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
            segment.arcSize = large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL;
            sink_->AddArc(&segment);
        }
        cx_ = x;
        cy_ = y;
    }

    bool step(char& cmd) {
        const bool rel = cmd >= 'a' && cmd <= 'z';
        switch (cmd) {
        case 'M':
        case 'm': {
            float x = 0.0f;
            float y = 0.0f;
            if (!number(x) || !number(y)) {
                return false;
            }
            if (rel) {
                x += cx_;
                y += cy_;
            }
            move_to(x, y);
            prev_cmd_ = cmd;
            cmd = rel ? 'l' : 'L';
            return true;
        }
        case 'L':
        case 'l': {
            float x = 0.0f;
            float y = 0.0f;
            if (!number(x) || !number(y)) {
                return false;
            }
            if (rel) {
                x += cx_;
                y += cy_;
            }
            line_to(x, y);
            prev_cmd_ = cmd;
            return true;
        }
        case 'H':
        case 'h': {
            float x = 0.0f;
            if (!number(x)) {
                return false;
            }
            line_to(rel ? cx_ + x : x, cy_);
            prev_cmd_ = cmd;
            return true;
        }
        case 'V':
        case 'v': {
            float y = 0.0f;
            if (!number(y)) {
                return false;
            }
            line_to(cx_, rel ? cy_ + y : y);
            prev_cmd_ = cmd;
            return true;
        }
        case 'C':
        case 'c': {
            float x1 = 0.0f, y1 = 0.0f, x2 = 0.0f, y2 = 0.0f, x = 0.0f, y = 0.0f;
            if (!number(x1) || !number(y1) || !number(x2) || !number(y2)
                || !number(x) || !number(y)) {
                return false;
            }
            if (rel) {
                x1 += cx_; y1 += cy_;
                x2 += cx_; y2 += cy_;
                x += cx_; y += cy_;
            }
            cubic_to(x1, y1, x2, y2, x, y);
            prev_cmd_ = cmd;
            return true;
        }
        case 'S':
        case 's': {
            float x2 = 0.0f, y2 = 0.0f, x = 0.0f, y = 0.0f;
            if (!number(x2) || !number(y2) || !number(x) || !number(y)) {
                return false;
            }
            if (rel) {
                x2 += cx_; y2 += cy_;
                x += cx_; y += cy_;
            }
            float x1 = cx_;
            float y1 = cy_;
            if (prev_cmd_ == 'C' || prev_cmd_ == 'c' || prev_cmd_ == 'S' || prev_cmd_ == 's') {
                x1 = 2.0f * cx_ - last_ctrl_x_;
                y1 = 2.0f * cy_ - last_ctrl_y_;
            }
            cubic_to(x1, y1, x2, y2, x, y);
            prev_cmd_ = cmd;
            return true;
        }
        case 'Q':
        case 'q': {
            float qx = 0.0f, qy = 0.0f, x = 0.0f, y = 0.0f;
            if (!number(qx) || !number(qy) || !number(x) || !number(y)) {
                return false;
            }
            if (rel) {
                qx += cx_; qy += cy_;
                x += cx_; y += cy_;
            }
            quad_to(qx, qy, x, y);
            prev_cmd_ = cmd;
            return true;
        }
        case 'T':
        case 't': {
            float x = 0.0f, y = 0.0f;
            if (!number(x) || !number(y)) {
                return false;
            }
            if (rel) {
                x += cx_;
                y += cy_;
            }
            float qx = cx_;
            float qy = cy_;
            if (prev_cmd_ == 'Q' || prev_cmd_ == 'q' || prev_cmd_ == 'T' || prev_cmd_ == 't') {
                qx = 2.0f * cx_ - last_ctrl_x_;
                qy = 2.0f * cy_ - last_ctrl_y_;
            }
            quad_to(qx, qy, x, y);
            prev_cmd_ = cmd;
            return true;
        }
        case 'A':
        case 'a': {
            float rx = 0.0f, ry = 0.0f, rotation = 0.0f, x = 0.0f, y = 0.0f;
            bool large = false;
            bool sweep = false;
            if (!number(rx) || !number(ry) || !number(rotation)
                || !flag(large) || !flag(sweep)
                || !number(x) || !number(y)) {
                return false;
            }
            if (rel) {
                x += cx_;
                y += cy_;
            }
            arc_to(rx, ry, rotation, large, sweep, x, y);
            prev_cmd_ = cmd;
            return true;
        }
        case 'Z':
        case 'z':
            finish_figure();
            cx_ = sx_;
            cy_ = sy_;
            prev_cmd_ = cmd;
            cmd = 0;
            return true;
        default:
            return false;
        }
    }

    std::string_view data_;
    size_t pos_ = 0;
    ID2D1GeometrySink* sink_;
    bool figure_open_ = false;
    float cx_ = 0.0f;
    float cy_ = 0.0f;
    float sx_ = 0.0f;
    float sy_ = 0.0f;
    float last_ctrl_x_ = 0.0f;
    float last_ctrl_y_ = 0.0f;
    char prev_cmd_ = 0;
};

}

Microsoft::WRL::ComPtr<ID2D1PathGeometry> svg_path_geometry(std::string_view data, ID2D1Factory* factory) {
    if (data.empty() || factory == nullptr) {
        return {};
    }
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> geometry;
    if (FAILED(factory->CreatePathGeometry(geometry.GetAddressOf()))) {
        return {};
    }
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geometry->Open(sink.GetAddressOf()))) {
        return {};
    }
    svg_parser parser(data, sink.Get());
    if (!parser.run()) {
        return {};
    }
    if (FAILED(sink->Close())) {
        return {};
    }
    return geometry;
}

}
