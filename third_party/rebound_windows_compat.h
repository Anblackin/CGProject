#pragma once
// REBOUND 5.0.1's Windows gettimeofday declaration uses this tag before its
// definition. C gives an undeclared parameter tag prototype scope, so MinGW
// treats the later definition as a conflicting type. Give it file scope.
struct timezone;
