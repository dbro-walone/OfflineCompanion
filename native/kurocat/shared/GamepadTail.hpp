#pragma once

#include "Gamepad.hpp"
#include "PartTextureWarp.hpp"

namespace kuropad {
struct TailPath {
    static constexpr int Steps = 18;
    static constexpr int FirstCoil = 2 * Steps;
    static constexpr int LastCoil = 8 * Steps;
    static constexpr int Tip = 9 * Steps;
    static constexpr int JoinOverlap = Steps / 6;
    std::array<Point, Tip + 1> points{};
    std::array<Point, Tip + 1> tangents{};
    std::array<float, Tip + 1> lengths{};

    // The two passes share the same centerline around the exposed bend and
    // clip at the same height. The inner coil sits left of this clip.
    Point frontLayerCut() const {
        return {(points[Steps].x+points[FirstCoil].x)/2, std::floor(points[Steps-1].y)};
    }

    TailPath(const Board& board, float time, float seatX, float seatY) {
        auto cubic = [&](int from, Point b, Point c, Point d) {
            const auto a = points[from];
            for (int i = 1; i <= Steps; ++i) {
                const float t = float(i) / Steps, u = 1 - t;
                points[from+i] = {u*u*u*a.x + 3*u*u*t*b.x + 3*u*t*t*c.x + t*t*t*d.x,
                                  u*u*u*a.y + 3*u*u*t*b.y + 3*u*t*t*c.y + t*t*t*d.y};
            }
        };
        auto wrapped = [&](float turn) {
            const auto p = coil(turn);
            return board.map(p.x,p.y);
        };
        points[0] = {seatX+kurorig::GamepadTailRootX,seatY+kurorig::GamepadTailRootY};
        const Point bend{seatX+kurorig::GamepadTailBendX,
                         board.center.y+kurorig::GamepadTailBendY+std::sin(time*3)*1.2f};
        cubic(0, {seatX+kurorig::GamepadTailFirstX,seatY+kurorig::GamepadTailFirstY},
                 {seatX+kurorig::GamepadTailSecondX,board.center.y+kurorig::GamepadTailSecondY}, bend);
        cubic(Steps, {bend.x+kurorig::GamepadTailReturnX,bend.y+kurorig::GamepadTailReturnY},
              board.map(kurorig::GamepadTailBridgeX,kurorig::GamepadTailBridgeY), wrapped(0));
        for (int i = FirstCoil+1; i <= LastCoil; ++i) {
            points[i] = wrapped(float(i-FirstCoil) / Steps * 3.14159265359f);
        }
        cubic(LastCoil, board.map(kurorig::GamepadTailTipC1X,kurorig::GamepadTailTipC1Y),
              board.map(kurorig::GamepadTailTipC2X,kurorig::GamepadTailTipC2Y),
              board.map(kurorig::GamepadTailTipX,kurorig::GamepadTailTipY));
        std::array<Point, Tip> edges{};
        for (int i = 0; i < Tip; ++i) {
            const float dx = points[i+1].x-points[i].x, dy = points[i+1].y-points[i].y;
            const float length = std::max(0.0001f,std::hypot(dx,dy));
            edges[i] = {dx/length,dy/length};
            lengths[i+1] = lengths[i] + length;
        }
        for (int i = 0; i <= Tip; ++i) {
            const auto a = edges[std::max(0,i-1)], b = edges[std::min(i,Tip-1)];
            const float length = std::max(0.0001f,std::hypot(a.x+b.x,a.y+b.y));
            tangents[i] = {(a.x+b.x)/length,(a.y+b.y)/length};
        }
    }
};

// Bake fur in the ordinary tail UV space once, then sample the nearest point on
// the visible centerline. Inverse mapping avoids overlapping triangles inside
// the tight coils. All passes use the same root-to-tip arc lengths and tangents.
constexpr int TailFurWidth = 496, TailFurHeight = 80;

inline partwarp::StripMeshResult warpTailFur(const TailPath& tail, int first, int last, float width,
                                            float thickness, const std::vector<uint8_t>& fur,
                                            std::vector<uint8_t>& pixels) {
    constexpr int scale = 2;
    const float radius = width / 2, pad = radius + 1.0f;
    float minX = tail.points[first].x, maxX = minX, minY = tail.points[first].y, maxY = minY;
    for (int i = first+1; i <= last; ++i) {
        const auto p = tail.points[i];
        minX = std::min(minX,p.x); maxX = std::max(maxX,p.x);
        minY = std::min(minY,p.y); maxY = std::max(maxY,p.y);
    }
    const float left = std::floor(minX-pad), top = std::floor(minY-pad);
    const int w = int(std::ceil(maxX+pad-left))*scale, h = int(std::ceil(maxY+pad-top))*scale;
    pixels.assign(w*h*4,0);
    std::vector<float> nearest(w*h,(radius+0.25f)*(radius+0.25f));
    const float uvScale = 100.0f / tail.lengths.back();
    constexpr auto uv = partwarp::TAIL_UV;
    for (int i = first; i < last; ++i) {
        const auto a = tail.points[i], b = tail.points[i+1];
        const float dx = b.x-a.x, dy = b.y-a.y;
        const float invLength2 = 1.0f / std::max(1e-8f,dx*dx+dy*dy);
        const int x0 = std::max(0,int(std::floor((std::min(a.x,b.x)-pad-left)*scale)));
        const int y0 = std::max(0,int(std::floor((std::min(a.y,b.y)-pad-top)*scale)));
        const int x1 = std::min(w,int(std::ceil((std::max(a.x,b.x)+pad-left)*scale)));
        const int y1 = std::min(h,int(std::ceil((std::max(a.y,b.y)+pad-top)*scale)));
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            const float ax = left+(x+0.5f)/scale-a.x, ay = top+(y+0.5f)/scale-a.y;
            const float t = std::clamp((ax*dx+ay*dy)*invLength2,0.0f,1.0f);
            const float rx = ax-t*dx, ry = ay-t*dy, distance2 = rx*rx+ry*ry;
            const int j = y*w+x;
            if (distance2 >= nearest[j]) continue;
            nearest[j] = distance2;
            const float coverage = std::clamp((radius-std::sqrt(distance2))*scale+0.5f,0.0f,1.0f);
            const auto n0 = tail.tangents[i], n1 = tail.tangents[i+1];
            const float tx = n0.x+(n1.x-n0.x)*t, ty = n0.y+(n1.y-n0.y)*t;
            const float along = tail.lengths[i]+(tail.lengths[i+1]-tail.lengths[i])*t;
            // Tangential extrapolation fills the round caps from the same UV strip.
            const float u = ((along+rx*tx+ry*ty)*uvScale-uv.x0)/(uv.x1-uv.x0);
            const float v = ((ry*tx-rx*ty)/thickness-uv.y0)/(uv.y1-uv.y0);
            float r, g, b, a;
            auto* out = pixels.data()+j*4;
            if (partwarp::samplePremulRGBA(fur.data(),TailFurWidth,TailFurHeight,
                    std::clamp(u,0.0f,1.0f),std::clamp(v,0.0f,1.0f),r,g,b,a)) {
                // Input and output are both native premultiplied BGRA.
                partwarp::writePixel(out,r*coverage,g*coverage,b*coverage,a*coverage,false);
            } else std::fill_n(out,4,0);
        }
    }
    return {left,top,float(w)/scale,float(h)/scale,w,h,true};
}
} // namespace kuropad
