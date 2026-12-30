"use client";
import Image from "next/image";
import Link from "next/link";
import { useText } from "@/components/LangProvider";

export default function NotFound() {
  const { t, to } = useText();
  return (
    <div className="center section">
      <Image src="/media/emblem.png" alt="" width={220} height={220} />
      <h1>{t.notFound.title}</h1><p className="lead">{t.notFound.text}</p>
      <Link href={to("/")} className="btn gold">{t.notFound.home}</Link>
    </div>
  );
}
