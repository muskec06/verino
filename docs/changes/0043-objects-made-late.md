# 0043: An object made inside the app begins at once

- Status: proposed
- Date: 2027-01-01
- Design version: 0.4
- Phase / task: Simora plan 45/03
- Affects: src/autobegin.cpp, src/verino.h (`detail::AutoBegin`)

## What the design says

Core objects stand at file scope, register themselves and begin before the app does.

## What we need instead

The same, and also: an object that is made after that (inside `VR_APP()`, in a function, as a `static` of a function) begins in its constructor.

```cpp
VR_APP() {
  vr::Pin led{pins::LED, vr::Output};   // was: no clock, no output, no word
  for (;;) { led.toggle(); vr::delay_ms(500); }
}
```

## Why

Such a program compiled and did nothing: the registration came after the only walk through the list. The object also stayed in the list with the address of a stack frame.

## Impact

- API: nothing changed. File scope stays the rule in examples and documents: objects there begin before the app, and a fault is fatal. A late one that cannot begin logs `begin failed`, and its `begin()`
  says why.
- Every Core class has its registration as its last member, so the object is whole when it begins.
- The destructor still does nothing: a `vr::Timer` or a pin's interrupt with an object that goes out of scope stays the app's fault.

## Questions for the design session

- Should `vr::Timer` and interrupts end with their object?
