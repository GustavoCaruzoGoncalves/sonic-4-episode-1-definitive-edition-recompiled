import { Icon } from "../icons";
export function Stars({ n, label }: { n: number; label: string }) {
  return <span className="stars" role="img" aria-label={label}>{[1, 2, 3, 4, 5].map((i) => <Icon key={i} name="star" size={18} filled={i <= Math.round(n)} />)}</span>;
}
