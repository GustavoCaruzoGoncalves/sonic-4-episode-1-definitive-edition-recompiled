"use client";
import { useText } from "@/components/LangProvider";

export default function Failure({ reset }: { error: Error; reset: () => void }) {
  const { t } = useText();
  return <div className="center section" role="alert"><h1>{t.failure.title}</h1><p className="lead">{t.failure.text}</p><button type="button" className="btn gold" onClick={reset}>{t.failure.retry}</button></div>;
}
