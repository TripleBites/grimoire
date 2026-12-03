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

typedef struct {
    Neuron n1;
    Neuron n2;
    Neuron n3;
} Network;

float sigmoid_activation(float x)
{
    return 1 / (1 + std::exp(-x));
}


float forward(Network  n, float x1, float x2)
{
    float y1 = sigmoid_activation(n.n1.w1 * x1 + n.n1.w2 * x2 + n.n1.b);
    float y2 = sigmoid_activation(n.n2.w1 * x1 + n.n2.w2 * x2 + n.n2.b);
    float y3 = sigmoid_activation(n.n3.w1 * y1 + n.n3.w2 * y2 + n.n3.b);
    return y3;
}

float mean_squared_error(Network n)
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

Network gradient_descent(Network n, size_t iterations)
{
	float eps = 1e-3;
    float rate = 5e-1;
	for(size_t i = 0; i < iterations; i++)
	{
        float dw11 = (mean_squared_error(Network{ Neuron{n.n1.w1 + eps, n.n1.w2, n.n1.b}, n.n2, n.n3}) - mean_squared_error(n)) / eps;
        float dw12 = (mean_squared_error(Network{ Neuron{n.n1.w1, n.n1.w2 + eps, n.n1.b}, n.n2, n.n3}) - mean_squared_error(n)) / eps;
        float db1 = (mean_squared_error(Network{ Neuron{n.n1.w1, n.n1.w2, n.n1.b + eps}, n.n2, n.n3}) - mean_squared_error(n)) / eps;
        float dw21 = (mean_squared_error(Network{n.n1, Neuron{n.n2.w1 + eps, n.n2.w2, n.n2.b}, n.n3}) - mean_squared_error(n)) / eps;
        float dw22 = (mean_squared_error(Network{n.n1, Neuron{n.n2.w1, n.n2.w2 + eps, n.n2.b}, n.n3}) - mean_squared_error(n)) / eps;
        float db2 = (mean_squared_error(Network{n.n1, Neuron{n.n2.w1, n.n2.w2, n.n2.b + eps}, n.n3}) - mean_squared_error(n)) / eps;
        float dw31 = (mean_squared_error(Network{n.n1, n.n2, Neuron{n.n3.w1 + eps, n.n3.w2, n.n3.b}}) - mean_squared_error(n)) / eps;
        float dw32 = (mean_squared_error(Network{n.n1, n.n2, Neuron{n.n3.w1, n.n3.w2 + eps, n.n3.b}}) - mean_squared_error(n)) / eps;
        float db3 = (mean_squared_error(Network{n.n1, n.n2, Neuron{n.n3.w1, n.n3.w2, n.n3.b + eps}}) - mean_squared_error(n)) / eps;
        n.n1.w1 -= rate * dw11;
        n.n1.w2 -= rate * dw12;
        n.n1.b -= rate * db1;
        n.n2.w1 -= rate * dw21;
        n.n2.w2 -= rate * dw22;
        n.n2.b -= rate * db2;
        n.n3.w1 -= rate * dw31;
        n.n3.w2 -= rate * dw32;
        n.n3.b -= rate * db3;
	}

	return n;
}

void print_network(Network n)
{
    printf("n1: w1 = %f, w2 = %f, b = %f\n", n.n1.w1, n.n1.w2, n.n1.b);
    printf("n2: w1 = %f, w2 = %f, b = %f\n", n.n2.w1, n.n2.w2, n.n2.b);
    printf("n3: w1 = %f, w2 = %f, b = %f\n", n.n3.w1, n.n3.w2, n.n3.b);
    printf("MSE: %f\n", mean_squared_error(n));

    for (const auto& set : training_set_xor) {
        float x1 = set[0];
        float x2 = set[1];
        float expected_out = set[2];
        float out = forward(n, x1, x2);
        printf("%f ^ %f = %f (%f)\n", x1, x2, out, expected_out);
    }
}
	
int main(void)
{
    srand(42);

    Network n = {
        {(float)rand() / RAND_MAX, 
         (float)rand() / RAND_MAX, 
         (float)rand() / RAND_MAX},
        {(float)rand() / RAND_MAX,
         (float)rand() / RAND_MAX,
         (float)rand() / RAND_MAX},
        {(float)rand() / RAND_MAX, 
         (float)rand() / RAND_MAX, 
         (float)rand() / RAND_MAX}
    };

    printf("=== Before Gradient Descent ===\n");
    print_network(n);
    
    n = gradient_descent(n, 100*1000);

    printf("\n====  After Gradient Descent ===\n");
    print_network(n);

    return 0;
}