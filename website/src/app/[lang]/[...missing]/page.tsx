import { notFound } from "next/navigation";
/** Any other address: the 404 page of the language in use. */
export const dynamicParams = true;
export default function Missing() {
  notFound();
}
