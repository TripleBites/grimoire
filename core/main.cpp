// https://filipposcaramuzza.dev/2024/06/11/implementing-a-neural-network-in-pure-c-ep2/
// https://github.com/SorawitChok/Neural-Network-from-scratch-in-Cpp/blob/main/layer.cpp

#include <iostream>
#include <cstdio>
#include <random>
#include <vector>
#include <array>
#include <cstddef>
#include <cmath>

inline constexpr std::array<std::array<float, 3>, 4> training_set_or{{
    {0.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 1.0f},
    {1.0f, 0.0f, 1.0f},
    {1.0f, 1.0f, 1.0f},
}};

inline constexpr std::array<std::array<float, 3>, 4> training_set_xor{{
    {0.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 1.0f},
    {1.0f, 0.0f, 1.0f},
    {1.0f, 1.0f, 0.0f},
}};

struct Neuron {
    float w1;
    float w2;
    float b;
};

float sigmoid_activation(float x)
{
    return 1 / (1 + std::exp(-x));
}


float forward(Neuron n, float x1, float x2)
{
    return sigmoid_activation(x1 * n.w1 + x2 * n.w2 + n.b);
}

float mean_squared_error(Neuron n)
{
	float distances = 0.f;

    for (const auto& set : training_set_xor) {
        float x1 = set[0];
        float x2 = set[1];
        float expected_out = set[2];
        float out = forward(n, x1, x2);
		distances += (expected_out - out) * (expected_out - out);
    }

    float result = (distances / training_set_xor.size());
	return result;
}

Neuron gradient_descent(Neuron n, size_t iterations)
{
	float eps = 1e-3;
    float rate = 5e-1;
	for(size_t i = 0; i < iterations; i++)
	{
        float dw1 = (mean_squared_error(Neuron{n.w1 + eps, n.w2, n.b}) - mean_squared_error(n)) / eps;
        float dw2 = (mean_squared_error(Neuron{n.w1, n.w2 + eps, n.b}) - mean_squared_error(n)) / eps;
        float db = (mean_squared_error(Neuron{n.w1, n.w2, n.b + eps}) - mean_squared_error(n)) / eps;
        n.w1 -= rate * dw1;
        n.w2 -= rate * dw2;
        n.b -= rate * db;
	}

	return n;
}

void print_model(Neuron n)
{
    printf("W1: %f, W2: %f, MSE: %f\n", n.w1, n.w2, mean_squared_error(n));
    for (const auto& set : training_set_xor) {
        printf("%f * %f + %f * %f = %f (%f)\n", set[0],
                                                n.w1, 
                                                set[1],
                                                n.w2, 
                                                forward(n, set[0], set[1]), 
                                                set[2]);
    }
}
	
int main(void)
{
    srand(42);

    Neuron n;
    n.w1 = (float)rand() / RAND_MAX;
    n.w2 = (float)rand() / RAND_MAX;
    n.b = (float)rand() / RAND_MAX;

    printf("=== Before Gradient Descent ===\n");
    print_model(n);

    n = gradient_descent(n, 100000);

    printf("\n===  After Gradient Descent ===\n");
    print_model(n);

    return 0;
}