# Mouse Virtual PS2

Um protótipo de mouse virtual desenvolvido em C para o PlayStation 2, utilizando o PS2SDK.

O projeto transforma o controle do PlayStation 2 em um dispositivo apontador, permitindo movimentar um cursor pela tela e interagir com elementos de demonstração por meio de cliques e seleção retangular.

![Mouse Virtual PS2](assets/mouse-virtual.png)


## Recursos atuais

- Movimento do cursor com o analógico esquerdo.
- Cursor gráfico com aparência pixelada.
- Seleção de elementos utilizando uma caixa retangular.
- Destaque visual dos elementos selecionados.
- Clique em uma área vazia para limpar a seleção.
- Interface gráfica nativa para PlayStation 2.

## Controles

| Controle | Função |
|---|---|
| Analógico esquerdo | Movimentar o cursor |
| X | Criar e confirmar uma seleção |
| O | Clique direito e posicionamento do marcador |

## Compilação

É necessário ter o PS2SDK instalado e configurado no ambiente.

Para compilar:

```bash
make
```

Para limpar os arquivos gerados:

```bash
make clean
```

O executável gerado é:

```text
mouse-virtual.elf
```

## Estado do projeto

Este projeto está em desenvolvimento.

A versão atual é um protótipo funcional de movimentação do cursor, cliques e seleção. Os elementos exibidos na tela são objetos de demonstração utilizados para testar as interações.

## Licença

Este projeto está disponível sob a licença MIT. Consulte o arquivo `LICENSE` para obter os termos completos.

Copyright (c) 2026 Prince Fagundes.
