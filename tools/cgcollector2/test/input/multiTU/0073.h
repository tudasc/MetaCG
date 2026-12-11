// Forwarding function template in the style of std::forward, instantiated with translation-unit-local lambda types
template <typename T>
T&& forwardTo(T& t) {
  return static_cast<T&&>(t);
}
