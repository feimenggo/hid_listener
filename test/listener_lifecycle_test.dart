import 'package:flutter_test/flutter_test.dart';
import 'package:hid_listener/hid_listener.dart';

class _Backend extends HidListenerBackend {
  final calls = <String>[];
  bool available = true;
  bool canStop = true;

  @override
  bool initialize() => true;

  @override
  bool registerKeyboard() {
    calls.add('keyboard+');
    return available;
  }

  @override
  bool registerMouse() {
    calls.add('mouse+');
    return available;
  }

  @override
  bool unregisterKeyboard() {
    calls.add('keyboard-');
    return canStop;
  }

  @override
  bool unregisterMouse() {
    calls.add('mouse-');
    return canStop;
  }
}

void main() {
  test('只在首个键盘订阅时启动，最后一个移除后可以重新启动', () {
    final backend = _Backend()..initialize();
    expect(backend.calls, isEmpty);
    final first = backend.addKeyboardListener((_) {})!;
    final second = backend.addKeyboardListener((_) {})!;
    backend.removeKeyboardListener(first);
    backend.removeKeyboardListener(first);
    expect(backend.calls, ['keyboard+']);
    backend.removeKeyboardListener(second);
    backend.removeKeyboardListener(second);
    final third = backend.addKeyboardListener((_) {})!;
    backend.removeKeyboardListener(third);
    expect(backend.calls, ['keyboard+', 'keyboard-', 'keyboard+', 'keyboard-']);
  });

  test('键盘和鼠标的订阅生命周期彼此独立', () {
    final backend = _Backend();
    final first = backend.addMouseListener((_) {})!;
    final second = backend.addMouseListener((_) {})!;
    final key = backend.addKeyboardListener((_) {})!;
    backend.removeMouseListener(first);
    backend.removeKeyboardListener(key);
    expect(backend.calls, ['mouse+', 'keyboard+', 'keyboard-']);
    backend.removeMouseListener(second);
    backend.removeMouseListener(second);
    expect(backend.calls.last, 'mouse-');
    expect(backend.addMouseListener((_) {}), isNotNull);
    expect(backend.calls,
        ['mouse+', 'keyboard+', 'keyboard-', 'mouse-', 'mouse+']);
  });

  test('注册失败时可以重试', () {
    final backend = _Backend()..available = false;
    expect(backend.addMouseListener((_) {}), isNull);
    expect(backend.addKeyboardListener((_) {}), isNull);
    backend.available = true;
    expect(backend.addMouseListener((_) {}), isNotNull);
    expect(backend.addKeyboardListener((_) {}), isNotNull);
    expect(backend.calls, ['mouse+', 'keyboard+', 'mouse+', 'keyboard+']);
  });

  test('不支持停止的后端复用已有注册', () {
    final backend = _Backend()..canStop = false;
    final id = backend.addKeyboardListener((_) {})!;
    backend.removeKeyboardListener(id);
    expect(backend.addKeyboardListener((_) {}), isNotNull);
    expect(backend.calls, ['keyboard+', 'keyboard-']);
  });
}
