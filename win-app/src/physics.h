#pragma once
#include <cmath>
#include <algorithm>

struct JellyPhysics {
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    float skewX = 0.0f;
    float skewY = 0.0f;
    float offsetX = 0.0f;
    float offsetY = 0.0f;

    float velScaleX = 0.0f;
    float velScaleY = 0.0f;
    float velSkewX = 0.0f;
    float velSkewY = 0.0f;
    float velOffX = 0.0f;
    float velOffY = 0.0f;

    float targetScaleX = 1.0f;
    float targetScaleY = 1.0f;
    float targetSkewX = 0.0f;
    float targetSkewY = 0.0f;
    float targetOffX = 0.0f;
    float targetOffY = 0.0f;

    float hover = 0.0f;
    float press = 0.0f;
    bool isHovered = false;
    bool isDragging = false;

    // Expanding water ripple
    float rippleX = 0.0f;
    float rippleY = 0.0f;
    float rippleRadius = 0.0f;
    float rippleAlpha = 0.0f;

    // Smooth edge-hide slide (0 = visible, 1 = tucked at edge)
    float hideProgress = 0.0f;
    float hideVel = 0.0f;
    float hideTarget = 0.0f;

    void SetHovered(bool h) {
        if (isHovered != h) {
            isHovered = h;
            if (!isDragging) {
                targetScaleX = h ? 1.024f : 1.0f;
                targetScaleY = h ? 1.024f : 1.0f;
            }
        }
    }

    void TriggerRipple(float localX, float localY) {
        rippleX = localX;
        rippleY = localY;
        rippleRadius = 4.0f;
        rippleAlpha = 0.92f;
    }

    void TriggerMorphPop() {
        velScaleX += 2.35f;
        velScaleY -= 2.05f;
        velSkewX += 14.0f;
    }

    void BeginDrag(float normX, float localX, float localY) {
        isDragging = true;
        targetScaleX = 1.055f;
        targetScaleY = 0.935f;
        velScaleX += 1.45f;
        velScaleY -= 1.85f;
        velSkewX += std::clamp(normX, -1.0f, 1.0f) * 26.0f;
        TriggerRipple(localX, localY);
    }

    void FeedDragVelocity(float vx, float vy) {
        if (!isDragging) return;
        // Clamp velocity in px/sec
        float cvx = std::clamp(vx, -2400.0f, 2400.0f);
        float cvy = std::clamp(vy, -2400.0f, 2400.0f);
        float nx = std::tanh(std::fabs(cvx) / 950.0f);
        float ny = std::tanh(std::fabs(cvy) / 950.0f);

        // Stretch along motion axis, squash perpendicular axis (volume-preserving jelly!)
        targetScaleX = 1.0f + 0.14f * nx - 0.08f * ny;
        targetScaleY = 1.0f + 0.14f * ny - 0.08f * nx;
        targetSkewX = std::clamp(cvx * 0.011f, -14.0f, 14.0f);
        targetSkewY = std::clamp(cvy * 0.006f, -7.0f, 7.0f);
        targetOffX = std::clamp(-cvx * 0.014f, -18.0f, 18.0f);
        targetOffY = std::clamp(-cvy * 0.014f, -18.0f, 18.0f);
    }

    void EndDrag(float releaseVx, float releaseVy) {
        if (!isDragging) return;
        isDragging = false;
        targetScaleX = isHovered ? 1.024f : 1.0f;
        targetScaleY = isHovered ? 1.024f : 1.0f;
        targetSkewX = 0.0f;
        targetSkewY = 0.0f;
        targetOffX = 0.0f;
        targetOffY = 0.0f;

        // Release rebound impulse for Q-bounce settle
        float speed = std::sqrt(releaseVx * releaseVx + releaseVy * releaseVy);
        float boost = std::clamp(speed / 900.0f, 0.25f, 1.35f);
        if (std::fabs(releaseVx) >= std::fabs(releaseVy)) {
            velScaleX -= 1.6f * boost;
            velScaleY += 1.9f * boost;
        } else {
            velScaleX += 1.9f * boost;
            velScaleY -= 1.6f * boost;
        }
        velOffX += std::clamp(releaseVx * 0.08f, -90.0f, 90.0f);
        velOffY += std::clamp(releaseVy * 0.08f, -90.0f, 90.0f);
    }

    void Step(float dt) {
        dt = std::clamp(dt, 0.001f, 0.033f);

        auto springStep = [dt](float& val, float& vel, float target, float k, float d) {
            float acc = (target - val) * k - vel * d;
            vel += acc * dt;
            val += vel * dt;
        };

        // Soft-body Q-bounce spring parameters
        float kScale = isDragging ? 240.0f : 285.0f;
        float dScale = isDragging ? 15.5f : 13.5f;
        springStep(scaleX, velScaleX, targetScaleX, kScale, dScale);
        springStep(scaleY, velScaleY, targetScaleY, kScale, dScale);
        springStep(skewX, velSkewX, targetSkewX, 220.0f, 14.0f);
        springStep(skewY, velSkewY, targetSkewY, 220.0f, 14.0f);
        springStep(offsetX, velOffX, targetOffX, 240.0f, 15.0f);
        springStep(offsetY, velOffY, targetOffY, 240.0f, 15.0f);

        // Clamp safety bounds
        scaleX = std::clamp(scaleX, 0.72f, 1.32f);
        scaleY = std::clamp(scaleY, 0.72f, 1.32f);
        skewX = std::clamp(skewX, -20.0f, 20.0f);
        skewY = std::clamp(skewY, -12.0f, 12.0f);
        offsetX = std::clamp(offsetX, -26.0f, 26.0f);
        offsetY = std::clamp(offsetY, -26.0f, 26.0f);

        // Smooth hover / press blend
        float hoverT = isHovered ? 1.0f : 0.0f;
        float pressT = isDragging ? 1.0f : 0.0f;
        hover += (hoverT - hover) * std::min(1.0f, dt * 12.0f);
        press += (pressT - press) * std::min(1.0f, dt * 16.0f);

        // Ripple expansion
        if (rippleAlpha > 0.002f) {
            rippleRadius += dt * 320.0f;
            rippleAlpha *= std::exp(-dt * 4.2f);
            if (rippleAlpha < 0.002f) rippleAlpha = 0.0f;
        }

        // Edge auto-hide spring
        springStep(hideProgress, hideVel, hideTarget, 190.0f, 18.0f);
        hideProgress = std::clamp(hideProgress, 0.0f, 1.0f);
    }

    bool IsAnimating() const {
        if (isDragging) return true;
        if (rippleAlpha > 0.004f) return true;
        if (std::fabs(scaleX - targetScaleX) > 0.0015f || std::fabs(velScaleX) > 0.015f) return true;
        if (std::fabs(scaleY - targetScaleY) > 0.0015f || std::fabs(velScaleY) > 0.015f) return true;
        if (std::fabs(skewX - targetSkewX) > 0.05f || std::fabs(velSkewX) > 0.15f) return true;
        if (std::fabs(skewY - targetSkewY) > 0.05f || std::fabs(velSkewY) > 0.15f) return true;
        if (std::fabs(offsetX - targetOffX) > 0.15f || std::fabs(velOffX) > 0.5f) return true;
        if (std::fabs(offsetY - targetOffY) > 0.15f || std::fabs(velOffY) > 0.5f) return true;
        if (std::fabs(hideProgress - hideTarget) > 0.002f || std::fabs(hideVel) > 0.01f) return true;
        float hoverT = isHovered ? 1.0f : 0.0f;
        if (std::fabs(hover - hoverT) > 0.005f) return true;
        if (press > 0.005f) return true;
        return false;
    }
};
