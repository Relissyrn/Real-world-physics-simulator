#include <iostream>
#include <cmath>
#include <vector>

struct Model {
    const double g = 9.81; 
    const double m1 = 1.0; 
    const double m2 = 1.0; 
    const double L1 = 1.0; 
    const double L2 = 1.0; 
};

struct State {
    double theta1; 
    double theta2; 
    double omega1; 
    double omega2; 
};

void computeAccelerations(const Model& m, const State& s, double& alpha1, double& alpha2) {
    double delta = s.theta1 - s.theta2;
    double sin_d = std::sin(delta);
    double cos_d = std::cos(delta);
    
    double denom = 2.0 * m.m1 + m.m2 - m.m2 * std::cos(2.0 * delta);

    double num1 = -m.g * (2.0 * m.m1 + m.m2) * std::sin(s.theta1)
                  - m.m2 * m.g * std::sin(s.theta1 - 2.0 * s.theta2)
                  - 2.0 * sin_d * m.m2 * (s.omega2 * s.omega2 * m.L2 + s.omega1 * s.omega1 * m.L1 * cos_d);
    alpha1 = num1 / (m.L1 * denom);

    double num2 = 2.0 * sin_d * (s.omega1 * s.omega1 * m.L1 * (m.m1 + m.m2)
                  + m.g * (m.m1 + m.m2) * std::cos(s.theta1)
                  + s.omega2 * s.omega2 * m.L2 * m.m2 * cos_d);
    alpha2 = num2 / (m.L2 * denom);
}

void step(const Model& m, State& s, double dt) {
    double alpha1 = 0.0, alpha2 = 0.0;
    
    computeAccelerations(m, s, alpha1, alpha2);

    s.omega1 += alpha1 * dt;
    s.omega2 += alpha2 * dt;

    s.theta1 += s.omega1 * dt;
    s.theta2 += s.omega2 * dt;
}

int main() {
    Model model;

    State state = {M_PI / 2.0, M_PI / 2.0, 0.0, 0.0};

    const double dt = 0.001; 
    const int steps = 5000; 

    for (int i = 0; i < steps; ++i) {
        step(model, state, dt);


        if (i % 500 == 0) {
            
        }
    }

    return 0;
}