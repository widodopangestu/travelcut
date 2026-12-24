import type { ReactNode } from 'react';
import ReactMarkdown from 'react-markdown';
import remarkGfm from 'remark-gfm';
import { slugify } from './guides';

function textOf(node: ReactNode): string {
  if (typeof node === 'string' || typeof node === 'number') {
    return String(node);
  }
  if (Array.isArray(node)) {
    return node.map(textOf).join('');
  }
  if (node && typeof node === 'object' && 'props' in node) {
    return textOf((node as { props: { children?: ReactNode } }).props.children);
  }
  return '';
}

interface Props {
  text: string;
  // A link to another guide ("02-ingest.md#bagian") opens it in the panel.
  onGuideLink?: (file: string, section?: string) => void;
}

export function Markdown({ text, onGuideLink }: Props) {
  const heading =
    (Tag: 'h1' | 'h2' | 'h3') =>
    ({ children }: { children?: ReactNode }) => <Tag id={slugify(textOf(children))}>{children}</Tag>;
  return (
    <div className="guide">
      <ReactMarkdown
        remarkPlugins={[remarkGfm]}
        components={{
          h1: heading('h1'),
          h2: heading('h2'),
          h3: heading('h3'),
          a: ({ href, children }) => {
            const guide = href ? /^([\w-]+\.md)(?:#(.*))?$/.exec(href) : null;
            if (guide && onGuideLink) {
              return (
                <a
                  href={`#${guide[1]}`}
                  onClick={(e) => {
                    e.preventDefault();
                    onGuideLink(guide[1] ?? '', guide[2]);
                  }}
                >
                  {children}
                </a>
              );
            }
            return (
              <a href={href} target="_blank" rel="noreferrer noopener">
                {children}
              </a>
            );
          },
          table: ({ children }) => (
            <div className="overflow-x-auto">
              <table>{children}</table>
            </div>
          ),
        }}
      >
        {text}
      </ReactMarkdown>
    </div>
  );
}
