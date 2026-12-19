#include "render/math.hpp"
#include "test.hpp"

using namespace supreme::render;

TEST_CASE("render: game coordinates map to a right-handed Y-up frame") {
  // Downhill (+z in game) is forward (-Z), "up" (-y in game) is +Y, +x stays on the right.
  const Vec3 downhill = fromGame(0, 0, 1);
  const Vec3 up = fromGame(0, -1, 0);
  const Vec3 right = fromGame(1, 0, 0);
  CHECK(downhill.z == -1.0f);
  CHECK(up.y == 1.0f);
  // Right-handed: right x up = backward (+Z), i.e. -forward.
  const Vec3 back = cross(right, up);
  CHECK_NEAR(back.z, -downhill.z, 1e-6);
}

TEST_CASE("render: lookAt and perspective put the target in the middle of the screen") {
  const Vec3 eye{10, 5, 20};
  const Vec3 target{10, 5, 0};
  const Mat4 view = Mat4::lookAt(eye, target, {0, 1, 0});
  const Vec3 inView = view.transformPoint(target);
  CHECK_NEAR(inView.x, 0.0, 1e-5);
  CHECK_NEAR(inView.y, 0.0, 1e-5);
  CHECK_NEAR(inView.z, -20.0, 1e-4);  // in front of the camera = -Z
  const Mat4 clip = Mat4::perspective(1.0f, 16.0f / 9.0f, 0.5f, 5000.0f) * view;
  const Vec3 ndc = clip.transformPoint(target);
  CHECK_NEAR(ndc.x, 0.0, 1e-5);
  CHECK_NEAR(ndc.y, 0.0, 1e-5);
  CHECK(ndc.z > -1.0f && ndc.z < 1.0f);
}

TEST_CASE("render: fly camera forward, right and lookTowards agree") {
  FlyCamera cam;
  CHECK_NEAR(cam.forward().z, -1.0, 1e-6);
  CHECK_NEAR(cam.right().x, 1.0, 1e-6);
  cam.position = {0, 0, 0};
  cam.lookTowards({3, 4, 0});
  const Vec3 f = cam.forward();
  CHECK_NEAR(f.x, 0.6, 1e-5);
  CHECK_NEAR(f.y, 0.8, 1e-5);
  CHECK_NEAR(f.z, 0.0, 1e-5);
  CHECK_NEAR(dot(cam.forward(), cam.right()), 0.0, 1e-6);
}

TEST_CASE("render: matrix product order") {
  const Mat4 m = Mat4::translation({1, 2, 3}) * Mat4::scale(2.0f);
  const Vec3 p = m.transformPoint({1, 1, 1});
  CHECK_NEAR(p.x, 3.0, 1e-6);
  CHECK_NEAR(p.y, 4.0, 1e-6);
  CHECK_NEAR(p.z, 5.0, 1e-6);
}
