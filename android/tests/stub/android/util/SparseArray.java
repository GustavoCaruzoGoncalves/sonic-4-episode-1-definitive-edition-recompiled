package android.util;

import java.util.TreeMap;

/** What the touch settings use of it: the one in android.jar only throws. */
public class SparseArray<E> {
    private final TreeMap<Integer, E> map = new TreeMap<>();
    public E get(int key) { return map.get(key); }
    public void put(int key, E value) { map.put(key, value); }
    public void remove(int key) { map.remove(key); }
    public void clear() { map.clear(); }
    public int size() { return map.size(); }
    public int keyAt(int index) { return (Integer) map.keySet().toArray()[index]; }
    @SuppressWarnings("unchecked") public E valueAt(int index) { return (E) map.values().toArray()[index]; }
}
