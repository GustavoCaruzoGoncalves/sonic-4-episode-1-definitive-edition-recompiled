export function Avatar({ name, big, state }: { name: string; big?: boolean; state?: "offline" | "online" | "playing" }) {
  return (
    <span className={big ? "avatar big" : "avatar"} aria-hidden="true">
      {[...name.trim()][0] ?? "?"}
      {state && <span className={`dot ${state}`} />}
    </span>
  );
}
